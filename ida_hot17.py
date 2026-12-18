"""Run via idat only on a temporary copy of the exact 98745 .text database."""
from pathlib import Path
import hashlib,json,traceback
import ida_auto,ida_bytes,ida_funcs,ida_hexrays,ida_pro,ida_segment,ida_ua
import idc


def main():
    directory=Path(idc.ARGV[1])
    seg=ida_segment.get_first_seg()
    base=seg.start_ea-4096
    assert base==0x140000000 and (directory/"copy.i64").is_file()
    assert hashlib.sha256(ida_bytes.get_bytes(seg.start_ea,55450525)).hexdigest()==(
        "c5c18718c7ba048897203fbd45ad72f8aff73c40c362607e9c2a1b301c06fd0a")
    assert ida_hexrays.init_hexrays_plugin()
    ida_auto.enable_auto(False)
    with (directory/"results.jsonl").open("x",encoding="utf8") as results:
        for first,end in json.loads((directory/"targets.json").read_text()):
            ea=base+first
            item=dict(rva=hex(first),end=hex(end))
            if 0<end-first<=16384:
                item["span_sha256"]=hashlib.sha256(ida_bytes.get_bytes(ea,end-first)).hexdigest()
            try:
                f=ida_funcs.get_func(ea)
                # For leaf routines without .pdata, request IDA's own bound
                # only in the explicitly selected scratch-owner workflow.
                if not f and first==end and len(idc.ARGV)>2 and idc.ARGV[2]=="owner":
                    ida_funcs.add_func(ea)
                    f=ida_funcs.get_func(ea)
                    if not f:raise ValueError("no leaf boundary")
                    end=f.end_ea-base
                if not f:
                    address=ea
                    while address<base+end:
                        width=ida_bytes.get_item_size(address) if ida_bytes.is_code(ida_bytes.get_flags(address)) else ida_ua.create_insn(address)
                        if not width:raise ValueError("unrecognized instruction")
                        address+=width
                    if address!=base+end:raise ValueError("boundary")
                    ida_funcs.add_func(ea,address)
                    f=ida_funcs.get_func(ea)
                if f:item["ida_extent"]=[hex(f.start_ea-base),hex(f.end_ea-base)]
                # Persist the bounded instruction listing for local review of split
                # unwind ranges. Do not equate that span with a C++ function.
                if end-first<=4096:
                    cursor=ea
                    listing=[]
                    while cursor<base+end:
                        insn=ida_ua.insn_t()
                        length=ida_ua.decode_insn(insn,cursor)
                        if not length or cursor+length>base+end:break
                        listing.append([hex(cursor-base),idc.generate_disasm_line(cursor,0)])
                        cursor+=length
                    if cursor==base+end:item["instructions"]=listing
                if not f:raise ValueError("no IDA owner")
                if len(idc.ARGV)>2 and idc.ARGV[2]=="owner":
                    import idautils
                    if f.end_ea-f.start_ea>16384 or not (f.start_ea<=ea<f.end_ea):
                        raise ValueError("unexpected owner")
                    ea=f.start_ea
                    item["call_sites"]=[hex(x-base) for x in idautils.CodeRefsTo(ea,False)]
                    item["owner_rva"]=hex(ea-base)
                elif f.start_ea!=ea or f.end_ea!=base+end:
                    raise ValueError("different IDA extent")
                fail=ida_hexrays.hexrays_failure_t()
                code=ida_hexrays.decompile(ea,fail,ida_hexrays.DECOMP_NO_CACHE)
                if not code:raise ValueError(fail.desc())
                item["code"]=str(code)
                del code
            except Exception as ex:
                item["error"]=str(ex)
            print(json.dumps(item),file=results,flush=True)

if __name__=="__main__":
    try:main()
    except Exception:
        traceback.print_exc()
        ida_pro.qexit(1)
    else:ida_pro.qexit(0)
