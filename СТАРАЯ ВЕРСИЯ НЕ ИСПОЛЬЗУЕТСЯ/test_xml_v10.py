"""Differential XML projection across nested ownership and serialization cases."""
from concurrent.futures import ThreadPoolExecutor
import ctypes as c
from functools import partial
import os
import random
import unittest
from unittest.mock import patch
import core
import native
import xml.etree.ElementTree as ET

DATA="Base.SC2Data/GameData/unitdata.xml"
TRIGGER="Triggers"
def reference(name,blob):
    with patch.dict(os.environ,SC2_ACCEL_SAVED_XML="off"):
        return core.parse_component(name,blob,"ruRU")

def native_rows(name,blob):
    return native.saved_records(blob,name,core.kind(name,"ruRU"),core.data_domain(name))

def make_data(i):
    rng=random.Random(i)
    choices=['&lt;','&gt;','&amp;','&quot;','&#13;','&#10;','&#09;',"'","𐎀","😀","字","текст",
             '  ', ' &amp;&quot;&gt; ', '\n','\r\n','\t','ϐ','', '0','™','&#x1F60A;','\uE123']
    def value():
        return "".join(rng.choices(choices,k=rng.randint(0,8)))
    parts=['<Catalog>\r\n']
    for j in range(1+i%9):
        parts.append(f'<CThing id="id{j%3}" a="{value()}" Id="{value()}">')
        for k in range(i%4+1):
            parts.append(f'<Name value="{value()}"/><A tag="tag" value="{value()}">{value()}'
                         f'<B val="x"/>{value()}</A>')
        parts.append('<File value="Путь/вид.DDS"/><File value="two.m3"/>')
        parts.append(f'<Empty>{value()}</Empty></CThing>{value()}')
    parts.append("</Catalog>")
    return "".join(parts).encode()

def make_graph(i):
    rng=random.Random(137+i)
    parts=["<TriggerData>"]
    for lib in range(i%3+1):
        if lib:parts.append(f'<Library Id="L{lib}">')
        kinds=("Trigger","Variable","Category","FunctionCall","Param","PresetValue","Structure","Preset")
        for j in range(i%20+3):
            typ=rng.choice(kinds)
            parts.append(f'<Element Type="{typ}" Id="{j%7}" Foo="t{j}">')
            for k in range(rng.randint(0,7)):
                tag=rng.choice(("Item","Action","Value","Nested"))
                r=rng.choice(kinds)
                module=rng.choice((' Library="L1"',' Library=""',''))
                parts.append(f'<{tag} Type="{r}" Id="{rng.randrange(7)}"{module}>'
                             '<Inner Type="Variable" Id="2"/> A &amp; B</'+tag+'>')
            parts.append('</Element>\r\n')
        if lib:parts.append('</Library>')
    parts.append('</TriggerData>')
    return "".join(parts).encode()

LAYOUT="Base.SC2Data\\UI\\Язык.Русский.SC2Layout"
def make_layout(i):
    rng=random.Random(i)
    choices=['name="Alpha"','Name="Alpha"','name="中文" id="3"', 'name="" Name="Y"', 'id="z"',
             'name="組織" type=""', 'name="Имя &amp; 😀" type="Button"', 'type="Template"', '']
    def frame(depth):
        tag=rng.choice(("Frame","FrameDesc","Desc","Root","Anchor","Слой"))
        key=rng.choice(choices)
        body="".join(frame(depth-1) for _ in range(rng.randrange(4))) if depth else ""
        return f'<{tag} {key} value="item">text{body}tail</{tag}>'
    return frame(2+i%4).encode()

class SavedXml(unittest.TestCase):
    def test_ui_layout(self):
        for xml in ('<Desc><Frame name="B"/><Frame name="B"/></Desc>',
                    '<Frame name="Root" type="Layer"><Frame name="Button"><Anchor side="Top"/></Frame>'
                    '<Frame Name="Button"><Anchor name="Top"/></Frame></Frame>',
                    '<Desc name=""><Box id="header"><Param name="" Name="标题" type="Title"/></Box></Desc>',
                    '<Desc name="1"><Text>ignored</Text><Text>ignored</Text></Desc>'):
            self.assertSame(LAYOUT,xml)
        for i in range(120):
            self.assertSame(LAYOUT,make_layout(i))
        self.assertIsNone(native_rows(LAYOUT,b"<Frame>"*129+b"</Frame>"*129))
    def test_boundaries(self):
        cases=[b'<Catalog><X id="x">\xff\xfa</X></Catalog>', b'<Catalog><X id="x">\x03</X></Catalog>',
               b'<?XML version="1.0"?><Catalog/>', b'<Catalog><X id="x">&#1;</X></Catalog>',
               b'<Catalog><X id="x">&#xDFFF;</X></Catalog>',b'<Catalog><X id="x">&#xFFFE;</X></Catalog>',
               b'<Catalog><X id="x"><!-->',b'<?xml version="1.0" standalone="YES"?><Catalog/>']
        for blob in cases:
            self.assertIsNone(native_rows(DATA,blob))
            expected=reference(DATA,blob)
            with patch.dict(os.environ,SC2_ACCEL_SAVED_XML="all"):
                self.assertEqual(core.parse_component(DATA,blob,"ruRU"),expected)

    def assertSame(self,name,xml):
        blob=xml.encode() if isinstance(xml,str) else xml
        expected,_,_,warnings=reference(name,blob)
        self.assertFalse(warnings)
        self.assertEqual(native_rows(name,blob),expected)
    def test_graph(self):
        self.assertSame(TRIGGER,"""<TriggerData>
        <Element Id="5" Type="Category"><Item Type="Trigger" Id="1"/></Element>
        <Element Id="1" Type="Trigger"><Action Type="FunctionCall" Id="f"/></Element>
        <Element Id="f" Type="FunctionCall"><Action Type="Param" Id="p"/></Element>
        <Element Id="p" Type="Param"><Action Type="FunctionCall" Id="f"/><Var Type="Variable" Id="v"/></Element>
        <Library Id="10"><Element Type="Variable" Id="v"><Item Type="Trigger" Id="1" Library=""/></Element></Library>
        <Element Id="v" Type="Variable"><Value>вложенный &lt;текст&gt;</Value></Element>
        <Element Id="1" Type="Trigger"><Value Type="Variable" Id="v" Library="10"/></Element>
        </TriggerData>""")
        self.assertSame("example.SC2Lib",'<Library Id="0"><Element Id="a" Type="ParamDef"/></Library>')
    def test_ambiguous_categories(self):
        for size in (1,46,47,48,50):
            parts=['<TriggerData><Element Type="Trigger" Id="A"/>']
            for i in range(size):
                target='Type="Category" Id="'+str(i-1)+'"' if i else 'Type="Trigger" Id="A"'
                parts.append(f'<Element Type="Category" Id="{i}"><Item {target}/></Element>')
            self.assertSame(TRIGGER,"".join(parts)+"</TriggerData>")
            self.assertSame(TRIGGER,"".join(parts)+parts[1]+"</TriggerData>")
    def test_catalog(self):
        self.assertSame(DATA,"""<Catalog><Ignore/>
        <CUnit id="Q" Id="Свойство"><Name/><Name value="second"/>
        <A value="file.M3"/><N value="x"><B attribute="&quot;" value="Пример.png"/></N>
        <Empty></Empty><!-- comment --><Data><![CDATA[<display>]]><?x 123?></Data></CUnit>
        <CUnit id="Q" value="s"/><CUnit id=""/></Catalog>""")
        self.assertSame(DATA,b'\xef\xbb\xbf<?xml version="1.0" encoding="UTF-8"?><Catalog/>')
        self.assertSame(DATA,'<Catalog><X id="x"><!-- comment --></X>tail<?pi x?></Catalog>')
    def test_invalid_or_unsupported(self):
        for xml in ('<Catalog xmlns="test"><Row id="a"/></Catalog>', '<broken>',
                    '<Catalog><A id="1" attr="&unknown;"/></Catalog>', '<C/>',
                    '<Catalog><X a="x" a="y"/></Catalog>','<Catalog><X id="x">\0</X></Catalog>',
                    '<Catalog><A xml:space="preserve"/></Catalog>',
                    '<!DOCTYPE Catalog [<!ENTITY x "test">]><Catalog/>',
                    '<?xml version="1.0" encoding="iso-8859-1"?><Catalog/>'):
            self.assertIsNone(native_rows(DATA,xml.encode()))
        self.assertIsNone(native_rows(TRIGGER,b'<TriggerData><X><Library/></X></TriggerData>'))
        self.assertIsNone(native_rows(DATA,"<Catalog/>".encode("utf-16")))
        with patch.object(native,"_saved_xml",None):
            self.assertIsNone(native_rows(DATA,b"<Catalog/>"))
    def test_output_limits(self):
        blob=b'<Catalog><A id="x" value="z"/></Catalog>'
        buf=c.create_unicode_buffer(2)
        buf[1]="!"
        self.assertGreater(native._saved_xml(blob,len(blob),2,buf,1),1)
        self.assertEqual(buf[1],"!")
        self.assertEqual(native._saved_xml(None,0,1,buf,1),-1)
        self.assertEqual(native._saved_xml(blob,len(blob),2,None,1),-1)
        self.assertEqual(native._saved_xml(blob,len(blob),4,buf,2),-1)
        self.assertEqual(native._saved_xml(blob,33*1024*1024,1,buf,1),-1)
    def test_multiple_readers(self):
        inputs=[(DATA,make_data(j)) if j%2 else (TRIGGER,make_graph(j)) for j in range(80)]
        expected=[reference(name,blob)[0] for name,blob in inputs]
        with ThreadPoolExecutor(8) as pool:
            actual=list(pool.map(lambda item:native_rows(*item),inputs))
        for i,(a,b) in enumerate(zip(expected,actual)):
            self.assertEqual(a,b,i)
