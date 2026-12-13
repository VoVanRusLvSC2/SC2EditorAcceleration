#pragma once
static void checkIndex14(){
    using namespace catalog::assets14;
    auto row=[](unsigned parent,std::wstring s){return Row{parent,std::make_shared<const std::wstring>(std::move(s))};};
    Index a;
    a.rows={row(0,L"тест"),row(1,L"one"),row(0,L"two"),row(3,L"child")};
    for(unsigned i=0;i<2000;++i)a.rows.push_back(row(3,std::to_wstring(i)));
    a.build(nullptr);
    assert(a.order.size()==a.rows.size() && a.changed==2004);
    Index b;
    b.rows=a.rows;b.rows[0]=row(0,L"renamed");b.build(&a);
    assert(b.changed==2 && b.paths[2]==a.paths[2] && b.paths[1]!=a.paths[1]);
    Index c;
    c.rows.assign(b.rows.begin()+2,b.rows.end());
    for(auto& x:c.rows)if(x.parent)x.parent-=2;
    c.build(&b);
    assert(c.changed==0 && c.paths[1]==b.paths[3]);
    Index d;d.rows=c.rows;d.build(nullptr);
    assert(d.order==c.order);
    auto file=L".work\\test-"+std::to_wstring(GetCurrentProcessId())+L"-index14.tmp";
    assert(GetFileAttributesW(file.c_str())==INVALID_FILE_ATTRIBUTES);
    save(file,c);
    auto read=load(file);
    assert(read && read->order==c.order && read->rows==c.rows && read->changed==0);
    {
        File f(_wfsopen(file.c_str(),L"r+b",_SH_DENYRW),fclose);
        assert(f && !fseek(f.get(),-4,SEEK_END));
        unsigned bad=UINT_MAX;
        assert(fwrite(&bad,4,1,f.get())==1);
    }
    assert(!load(file));
    assert(DeleteFileW(file.c_str()));
}
