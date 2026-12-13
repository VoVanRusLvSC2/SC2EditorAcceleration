#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <string_view>
#include <stdexcept>
#include <xmllite.h>
#include <shlwapi.h>

// Per-document XmlLite reader. No DTDs or namespace translation. Unsupported
// inputs always return to ElementTree including its original diagnostic text.
namespace saved_xml {
using Text=std::wstring;
using View=std::wstring_view;
using Strings=std::vector<Text>;
constexpr size_t limit=64ull*1024*1024;

struct Rejected {};
static void require(bool valid) {if(!valid) throw Rejected{};}

struct Output {
    wchar_t* buffer;
    size_t capacity,used=0;
    void append(View value) {
        require(value.size()<=limit-used);
        if(used+value.size()<=capacity && !value.empty())
            std::memcpy(buffer+used,value.data(),value.size()*sizeof(wchar_t));
        used+=value.size();
    }
    void separator(wchar_t value) {
        require(used<limit);
        if(used<capacity) buffer[used]=value;
        ++used;
    }
    void field(View value) { append(value);separator(0); }
    void array(const Strings& strings) {
        bool first=true;
        for(auto& value:strings) {
            require(!value.empty());
            if(!first) separator(1);
            append(value);
            first=false;
        }
        separator(0);
    }
    void row(View id,View kind,View label,View asset,View xml,
             const Strings& values,const Strings& extra) {
        field(id);field(kind);field(label);field(asset);field(xml);
        array(values);array(extra);
    }
};

struct Attribute { Text key,value; };
struct Element {
    Text tag;
    std::vector<Attribute> attrs;
    size_t count=0;
    View get(View key,View fallback={}) const {
        for(size_t j=0;j<count;++j) if(attrs[j].key==key) return attrs[j].value;
        return fallback;
    }
    void fields(Strings& target) const {
        for(size_t j=0;j<count;++j) {
            const auto& a=attrs[j];
            if(!a.value.empty() && a.key!=L"id" && a.key!=L"Id") target.push_back(a.value);
        }
    }
    static void readName(IXmlReader* reader,Text& target) {
        UINT n=0;
        const wchar_t* text=nullptr;
        require(reader->GetNamespaceUri(&text,&n)==S_OK && !n);
        require(reader->GetLocalName(&text,&n)==S_OK && text && n);
        target.assign(text,n);
    }
    void read(IXmlReader* reader) {
        readName(reader,tag);
        count=0;
        HRESULT status=reader->MoveToFirstAttribute();
        while(status==S_OK) {
            require(count<4096);
            if(count==attrs.size()) attrs.emplace_back();
            auto& field=attrs[count++];
            readName(reader,field.key);
            require(field.key!=L"xmlns");
            UINT n=0;
            const wchar_t* value=nullptr;
            require(reader->GetValue(&value,&n)==S_OK && value);
            field.value.assign(value,n);
            status=reader->MoveToNextAttribute();
        }
        require(status==S_FALSE);
        if(count) require(reader->MoveToElement()==S_OK);
    }
};

// Match the Unicode representation produced by ElementTree.tostring, including
// the tail after a top-level row. Defer '>' until the first child or text.
struct Markup {
    Text text;
    bool pending=false;
    void reset() {text.clear();pending=false;}
    void escape(View value,bool attribute) {
        size_t mark=0;
        for(size_t j=0;j<value.size();++j) {
            const wchar_t* replacement=nullptr;
            switch(value[j]) {
                case L'&':replacement=L"&amp;";break;
                case L'<':replacement=L"&lt;";break;
                case L'>':replacement=L"&gt;";break;
                case L'"':if(attribute) replacement=L"&quot;";break;
                case L'\t':if(attribute) replacement=L"&#09;";break;
                case L'\r':if(attribute) replacement=L"&#13;";break;
                case L'\n':if(attribute) replacement=L"&#10;";break;
                default:break;
            }
            if(replacement) {
                text.append(value.substr(mark,j-mark));
                text+=replacement;
                mark=j+1;
            }
        }
        text.append(value.substr(mark));
        require(text.size()<=limit);
    }
    void open() {
        if(pending) {text+=L'>';pending=false;}
    }
    void start(const Element& el) {
        open();
        text+=L'<';
        text+=el.tag;
        for(size_t i=0;i<el.count;++i) {
            const auto& field=el.attrs[i];
            text+=L' ';
            text+=field.key;
            text+=L"=\"";
            escape(field.value,true);
            text+=L'"';
        }
        pending=true;
    }
    void data(View value) {
        if(!value.empty()) {open();escape(value,false);}
    }
    void close(View name) {
        if(pending) {text+=L" />";pending=false;}
        else {text+=L"</";text+=name;text+=L'>';}
    }
};

template<class Sink>
static void parse(IXmlReader* reader,Sink& sink) {
    XmlNodeType type;
    HRESULT status;
    int depth=0;
    bool root=false;
    Element el;
    Text tag;
    while((status=reader->Read(&type))==S_OK) {
        switch(type) {
        case XmlNodeType_Element: {
            require(depth<128 && (depth!=0 || !root));
            root=true;
            const bool empty=reader->IsEmptyElement()!=FALSE;
            el.read(reader);
            sink.begin(el,depth);
            if(empty) sink.end(el.tag,depth);
            else ++depth;
            break;
        }
        case XmlNodeType_EndElement:
            require(depth>0);
            Element::readName(reader,tag);
            sink.end(tag,--depth);
            break;
        case XmlNodeType_Whitespace:
        case XmlNodeType_CDATA:
        case XmlNodeType_Text: {
            UINT n=0;
            const wchar_t* value=nullptr;
            require(reader->GetValue(&value,&n)==S_OK);
            if(n) {require(value!=nullptr);sink.data(View(value,n));}
            break;
        }
        case XmlNodeType_XmlDeclaration:
        case XmlNodeType_Comment:
        case XmlNodeType_ProcessingInstruction:
            break;
        default:throw Rejected{};
        }
    }
    require(status==S_FALSE && root && !depth);
    sink.finish();
}

static bool symbol(View type) {
    return type==L"Trigger" || type==L"Variable" || type==L"FunctionDef" || type==L"ParamDef" ||
        type==L"Preset" || type==L"PresetValue" || type==L"Structure";
}
constexpr size_t absent=size_t(-1);
struct Node {
    Text type,id;
    bool visible=false;
    size_t parent=absent;
    unsigned parents=0;
    std::vector<size_t> edges;
};
struct Owner {
    size_t key;
    Text xml;
    Strings values;
};
struct Library {
    Text id;
    std::vector<Owner> owners;
};
struct TriggerGraph {
    Output& out;
    std::vector<Library> libraries;
    size_t library=0;
    std::unordered_map<Text,size_t> lookup;
    std::vector<Node> nodes;
    size_t current=absent;
    int rowDepth=0;
    bool emit=false;
    Strings fields;
    Markup xml;
    explicit TriggerGraph(Output& destination):out(destination) {}
    size_t node(View type,View id,View module) {
        Text ident;
        if(!module.empty()) {
            ident=L"lib_";ident+=module;ident+=L'_';
        }
        ident+=id;
        Text name(type);
        name+=wchar_t(1);
        name+=ident;
        auto found=lookup.try_emplace(std::move(name),nodes.size());
        if(found.second) {
            require(nodes.size()<1000000);
            auto& target=nodes.emplace_back();
            target.type=type;
            target.id=std::move(ident);
            target.visible=symbol(type);
        }
        return found.first->second;
    }
    void flush() {
        if(emit) {
            libraries[library].owners.push_back(Owner{current,std::move(xml.text),std::move(fields)});
            fields.clear();
            xml.reset();
        }
        current=absent;
        emit=false;
    }
    void begin(const Element& el,int depth) {
        if(current!=absent && depth<=rowDepth) flush();
        if(!depth) {
            require(el.tag==L"TriggerData" || el.tag==L"Library");
            auto& base=libraries.emplace_back();
            if(el.tag==L"Library") base.id=el.get(L"Id");
            return;
        }
        if(el.tag==L"Library") {
            // Nested libraries inside another row require ElementTree's full
            // traversal and are deliberately left on the reference path.
            require(depth==1 && library==0 && current==absent);
            library=libraries.size();
            libraries.emplace_back().id=el.get(L"Id");
            return;
        }
        const auto type=el.get(L"Type"),id=el.get(L"Id");
        const auto& module=libraries[library].id;
        if(current==absent) {
            if(depth!=(library?2:1) || el.tag!=L"Element" || type.empty() || id.empty()) return;
            current=node(type,id,module);
            rowDepth=depth;
            emit=nodes[current].visible;
        } else if(!type.empty() && !id.empty()) {
            auto ref=node(type,id,el.get(L"Library",module));
            nodes[current].edges.push_back(ref);
            if(depth==rowDepth+1 && el.tag==L"Item" && nodes[current].type==L"Category") {
                nodes[ref].parent=current;
                ++nodes[ref].parents;
            }
        }
        if(emit) {xml.start(el);el.fields(fields);}
    }
    void end(View tag,int depth) {
        if(current!=absent && depth<rowDepth) flush();
        if(emit) xml.close(tag);
        if(depth==1 && tag==L"Library") library=0;
    }
    void data(View value) {
        if(emit) xml.data(value);
    }
    void finish() {
        flush();
        Strings labels;
        std::vector<size_t> stack;
        std::vector<size_t> visited(nodes.size());
        size_t epoch=0,total=0;
        for(auto& lib:libraries) for(auto& owner:lib.owners) {
            auto key=owner.key;
            auto& root=nodes[key];
            visited[key]=++epoch;
            stack=root.edges;
            while(!stack.empty()) {
                require(++total<16000000);
                const auto next=stack.back();
                stack.pop_back();
                if(visited[next]==epoch) continue;
                visited[next]=epoch;
                auto& target=nodes[next];
                if(target.visible) owner.values.push_back(target.type+L"/"+target.id);
                else stack.insert(stack.end(),target.edges.begin(),target.edges.end());
            }
            labels.clear();
            while(key!=absent && labels.size()<48) {
                auto& ref=nodes[key];
                auto label=ref.type+L"/Name/"+ref.id;
                if(ref.parents>1 || std::find(labels.begin(),labels.end(),label)!=labels.end()) break;
                labels.push_back(std::move(label));
                key=ref.parent;
            }
            if(key!=absent) labels.clear();
            else std::reverse(labels.begin(),labels.end());
            out.row(root.id,root.type,root.type+L"/Name/"+root.id,L"",owner.xml,owner.values,labels);
        }
    }
};

// UI identities follow the same pre-order as layout_rows. Each frame only
// needs its own opening tag and unnamed direct children, never the subtree.
// Emit on close and include the assigned pre-order index as the fourth field.
struct LayoutFrame {
    Markup xml;
    Text label,kind;
    Strings attributes;
    size_t savedPath=0,savedOrdinal=0;
    unsigned next=0,position=0;
};
struct Layout {
    Output& out;
    LayoutFrame frames[128];
    Text path,ordinal;
    unsigned sequence=0;
    explicit Layout(Output& destination):out(destination){}
    void begin(const Element& el,int depth) {
        auto& current=frames[depth];
        current.savedPath=path.size();
        current.savedOrdinal=ordinal.size();
        current.next=0;
        if(depth) {
            auto& parent=frames[depth-1];
            if(!parent.label.empty() && el.get(L"name").empty()) {
                parent.xml.start(el);
                parent.xml.close(el.tag);
            }
            if(depth>1) ordinal+=L'.';
            ordinal+=std::to_wstring(parent.next++);
        }
        auto label=el.get(L"name");
        if(label.empty()) label=el.get(L"Name");
        if(label.empty()) label=el.get(L"id");
        current.label=label;
        if(label.empty()) return;
        auto type=el.get(L"type");
        current.kind=type.empty()?View(el.tag):type;
        current.position=sequence++;
        path+=L" > ";
        path+=label;
        path+=L" [";
        path+=current.kind;
        path+=L']';
        require(path.size()<=limit);
        current.xml.reset();
        current.xml.start(el);
        current.attributes.clear();
        for(size_t i=0;i<el.count;++i)
            if(!el.attrs[i].value.empty()) current.attributes.push_back(el.attrs[i].value);
    }
    void data(View) {}
    void end(View name,int depth) {
        auto& current=frames[depth];
        if(!current.label.empty()) {
            current.xml.close(name);
            out.field(path);
            out.field(current.kind);
            out.field(current.label);
            out.field(std::to_wstring(current.position));
            out.field(current.xml.text);
            out.array(current.attributes);
            out.field(ordinal);
        }
        path.resize(current.savedPath);
        ordinal.resize(current.savedOrdinal);
    }
    void finish() {}
};

inline bool media(View value) {
    auto offset=value.rfind(L'.');
    if(offset==View::npos || value.size()-offset>5) return false;
    wchar_t extension[6]{};
    for(size_t i=offset;i<value.size();++i) {
        auto ch=value[i];
        extension[i-offset]=ch>=L'A' && ch<=L'Z'?wchar_t(ch+32):ch;
    }
    View ext(extension);
    return ext==L".dds" || ext==L".png" || ext==L".jpg" || ext==L".jpeg" ||
        ext==L".tga" || ext==L".bmp" || ext==L".m3";
}
struct Catalog {
    Output& out;
    Markup xml;
    Strings fields,properties;
    Text id,type,label,asset;
    bool named=false;
    explicit Catalog(Output& destination):out(destination){}
    void flush() {
        if(id.empty()) return;
        out.row(id,type,label,asset,xml.text,fields,properties);
        fields.clear();properties.clear();
        id.clear();label.clear();asset.clear();xml.reset();
        named=false;
    }
    void begin(const Element& el,int depth) {
        if(!depth) {require(el.tag==L"Catalog");return;}
        if(depth==1) {
            flush();
            id=el.get(L"id");
            type=el.tag;
        }
        if(id.empty()) return;
        if(depth==2) {
            auto value=el.get(L"value");
            if(!named && el.tag==L"Name") {label=value;named=true;}
            if(asset.empty() && media(value)) asset=value;
        }
        xml.start(el);
        el.fields(fields);
        if(depth!=1) properties.push_back(el.tag);
        for(size_t i=0;i<el.count;++i) {
            const auto& key=el.attrs[i].key;
            if(key!=L"id" && key!=L"value") properties.push_back(key);
        }
    }
    void data(View value) {if(!id.empty()) xml.data(value);}
    void end(View name,int depth) {
        if(!depth) flush();
        else if(!id.empty()) xml.close(name);
    }
    void finish() {flush();}
};
}

// A complete record is seven UTF-16 fields, each terminated by NUL. U+0001
// separates nonempty list members. XML 1.0 does not allow either character.
// A short buffer returns the required length, a failure invalidates all output.
API int ProjectSavedXml(const unsigned char* input,unsigned bytes,int kind,wchar_t* output,
                        unsigned capacity) noexcept {
    using namespace saved_xml;
    if(!input || !output || !capacity || !bytes || bytes>32*1024*1024 ||
       (kind!=1 && kind!=2 && kind!=3) || std::memchr(input,0,bytes)) return -1;
    try {
        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(input,bytes));
        ComPtr<IXmlReader> reader;
        require(stream && SUCCEEDED(CreateXmlReader(__uuidof(IXmlReader),
                reinterpret_cast<void**>(reader.GetAddressOf()),nullptr)));
        require(SUCCEEDED(reader->SetProperty(XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit)));
        require(SUCCEEDED(reader->SetInput(stream.Get())));
        Output result{output,capacity};
        if(kind==1) {
            TriggerGraph graph(result);
            parse(reader.Get(),graph);
        } else if(kind==3) {
            Layout layout(result);
            parse(reader.Get(),layout);
        } else {
            Catalog catalog(result);
            parse(reader.Get(),catalog);
        }
        return static_cast<int>(result.used);
    } catch(...) {return -1;}
}
