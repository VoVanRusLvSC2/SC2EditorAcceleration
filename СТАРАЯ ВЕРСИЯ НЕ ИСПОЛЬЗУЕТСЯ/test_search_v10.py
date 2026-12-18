"""Differential checks for complete masks, pages, group views and cancellation."""
import ctypes as c
from concurrent.futures import ThreadPoolExecutor
import gc
import itertools
import random
import unittest
from unittest.mock import patch
import native as s

class Pages(unittest.TestCase):
    def setUp(self):
        opt=patch.multiple(s,PACKED=True,DIRECT_GROUP="initial",PAGE=True)
        opt.start()
        self.addCleanup(opt.stop)
    def test_pool_and_empty_inputs(self):
        idx=s.SearchIndex(["","a","аб","a","",""])
        self.assertTrue(hasattr(idx.rows,"_blob"))
        self.assertEqual(list(idx.rows),[b"",b"a","аб".encode(),b"a",b"",b""])
        self.assertEqual(idx.positions([]),list(range(6)))
        self.assertEqual(idx.positions(["а"]),[2])
        self.assertEqual(s.SearchIndex([]).positions(["a"]),[])
        self.assertEqual(idx.subset([]).positions(["a"]),[])
        self.assertEqual(idx.positions(["a"],0),[])
        embedded=s.SearchIndex(["a\0b","a","b"])
        self.assertFalse(hasattr(embedded.rows,"_blob"))
        self.assertEqual(embedded.positions(["b"]),[2])
    def test_subset_owns_pool_and_duplicates(self):
        group=s.SearchIndex(["", "xxx", "текст"]).subset([2,0,2,1])
        gc.collect()
        self.assertEqual(group.positions(["тек"]),[0,2])
        self.assertEqual(group.find(["xx"]),bytes([0,0,0,1]))
        self.assertEqual(group.positions([]),[0,1,2,3])
        self.assertIs(group._view._owner,group.rows)
    def test_continuation_across_partitions(self):
        rows=["unit %07d %s"%(i,"моряк" if i%7 else "рабочий") for i in range(71119)]
        idx=s.SearchIndex(rows)
        group=idx.subset(range(70000,-1,-1))
        for obj,data in ((idx,rows),(group,rows[70000::-1])):
            for team in (1,2,4,8,16):
                for query in ("unit","рабочий","007111","00000","нет"):
                    expected=[i for i,row in enumerate(data) if query in row]
                    self.assertEqual(obj.positions([query],777,workers=team),expected[:777])
                self.assertEqual(obj.positions(["unit","0069000"],workers=team),
                                 [i for i,x in enumerate(data) if "0069000" in x])
            self.assertIsNone(obj._previous)
            self.assertEqual(list(obj.iter_positions(["unit"],1)),list(range(len(data))))
    def test_page_boundaries(self):
        for size in (1,399,400,401,800,1024,2031,4097):
            obj=s.SearchIndex(["t"]*size)
            for batch in (128,399,400,600):
                with patch.object(s,"PAGE_STEP",batch):
                    self.assertEqual(list(obj.iter_positions(["t"])),list(range(size)))
                    self.assertEqual(obj.positions(["t"]),list(range(min(400,size))))
    def test_abort_does_not_consume_a_slot(self):
        index=s.SearchIndex(["unit"]*140000)
        for limit in (1,2,3,4):
            seq=itertools.count(1)
            with self.assertRaises(InterruptedError):
                list(index.iter_positions(["absent"],cancelled=lambda:next(seq)>=limit))
            self.assertEqual(s.budget.used,0)
        stream=index.iter_positions(["unit"])
        self.assertEqual(next(stream),0)
        self.assertEqual(s.budget.used,0)
        stream.close()
        self.assertIsNone(index._previous)
    def test_old_dll_fallback(self):
        with patch.multiple(s,_bind_pool=None,_bind_group=None,_page=None):
            idx=s.SearchIndex(["1","2","3"]).subset([2,0,1])
            self.assertEqual(idx.positions(["1"]),[1])
            self.assertEqual(list(idx.iter_positions(["2"])),[2])
            with patch.object(s,"_subset",None):
                self.assertEqual(idx.positions(["3"]),[0])
    def test_invalid_buffers(self):
        words=(c.c_char_p*1)(b"a")
        rows=(c.c_char_p*2)()
        self.assertEqual(s._bind_pool(b"x\0",2,rows,2),0)
        self.assertEqual(s._bind_pool(b"x",1,rows,1),0)
        self.assertEqual(s._bind_pool(b"abc\0",4,rows,1),1)
        out=(s.U*400)()
        ids=(s.U*1)(1)
        self.assertEqual(s._bind_group(rows,1,ids,1,rows),0)
        for cap,start,team in ((401,0,1),(0,0,1),(1,2,1),(400,0,17)):
            self.assertEqual(s._page(rows,1,None,1,words,1,out,cap,start,team),-1)
        self.assertEqual(s._page(rows,1,ids,1,words,1,out,10,0,1),-1)
        self.assertEqual(s._page(rows,1,None,1,None,0,out,1,0,1),-1)
    def test_mixed_queries(self):
        rng=random.Random(67)
        tokens=["триггер","assets","тест №7","a","𐐷","unit", "юнит",""]
        rows=[" ".join(rng.choices(tokens,k=4)) for i in range(5000)]
        pool=s.SearchIndex(rows)
        offset=rng.choices(range(len(rows)),k=4200)
        obj=pool.subset(offset)
        prepared=[rows[i] for i in offset]
        queries=[rng.choices(tokens,k=rng.randrange(1,5)) for _ in range(50)]
        with ThreadPoolExecutor(4) as threads:
            results=list(threads.map(lambda terms:obj.positions(terms,501,2),queries))
        for terms,hits in zip(queries,results):
            expected=[i for i,x in enumerate(prepared) if all(t in x for t in terms)]
            self.assertEqual(hits,expected[:501])
    def test_mask_refinements_and_ordering(self):
        rows=[f"unit {i} {'common' if i%29 else 'rare'} путь" for i in range(65971)]
        requests=[("unit",),("unit","rare"),("rare","unit"),("rare","unit","rare"),
                  ("rare","unit","1"),("rare","unit","11"),("1",),("путь","1"),
                  ("путь","1","нет"),("нет","путь","11")]
        answers=[bytes(all(t in row for t in q) for row in rows) for q in requests]
        for mode in (0,1,2,3):
            with patch.multiple(s,REFINE=mode,DROP_OLD=True,NARROW_MIN=1,RANK=16,RANK_MIN=1,
                                DIRECT_GROUP=False):
                idx=s.SearchIndex(rows)
                group=idx.subset(range(len(rows)-1,-1,-1))
                for q,correct in zip(requests,answers):
                    self.assertEqual(idx.find(q,2,cancelled=lambda:False),correct)
                    self.assertEqual(group.find(q,2,cancelled=lambda:False),correct[::-1])
                    self.assertEqual(group.positions(q,200,workers=2),
                                     [j for j,t in enumerate(correct[::-1]) if t][:200])
        self.assertEqual(s.budget.used,0)

    def test_mask_unchanged_after_aborted_refinement(self):
        with patch.multiple(s,REFINE=3,DROP_OLD=True,NARROW_MIN=1):
            idx=s.SearchIndex(["unit"]*140000)
            result=idx.find(["unit"],1)
            result.clear()
            prior=idx._previous
            sequence=itertools.count(0)
            with self.assertRaises(InterruptedError):
                idx.find(["unit","n"],2,cancelled=lambda:next(sequence)>=2)
            self.assertIs(idx._previous,prior)
            self.assertEqual(sum(idx.find(["unit","n"],1)),idx.length)
            self.assertEqual(s.budget.used,0)
    def test_partial_pages_never_replace_complete_candidates(self):
        with patch.multiple(s,PAGE_BATCH=True,PAGE_REUSE=400,PAGE_REUSE_MIN=0,
                            RANK=8,RANK_MIN=1,PAGE_STEADY=128):
            rows=[f"unit {i:04d} {'rare' if i%7==0 else 'main'}" for i in range(1500)]
            idx=s.SearchIndex(rows)
            self.assertEqual(idx.positions(["unit"]),list(range(400)))
            self.assertIsNone(idx._recent)
            self.assertEqual(idx.positions(["unit","1499"]),[1499])
            self.assertEqual(idx.positions(["rare"]),list(range(0,1500,7)))
            original=idx._recent
            self.assertTrue(original)
            self.assertEqual(idx.positions(["rare","unit"],limit=1),[0])
            self.assertEqual(idx.positions(["unit","rare","1400"]),[1400])
            self.assertEqual(idx.positions(["rare"],limit=2),[0,7])
            self.assertEqual(idx.positions(["rare","1400"]),[1400])
            self.assertEqual(idx.positions(["unit"],limit=401),list(range(401)))
            self.assertEqual(idx.positions(["unit","1499"]),[1499])
            self.assertEqual(idx.positions(["unit","missing"]),[])
            self.assertEqual(idx.positions(["unit","missing","still"]),[])
            self.assertEqual(idx.positions(["unit"]),list(range(400)))
            with patch.object(s,"PAGE_STEP",128):
                self.assertEqual(idx.positions(["main"],limit=980),
                                 [j for j in range(len(rows)) if j%7][:980])

    def test_refine_bounded_prefix_and_finish_tail(self):
        rows=[f"unit {i:06d} {'редкий' if i%31==0 else 'main'}" for i in range(165000)]
        with patch.object(s,"PAGE_PREFIX",8192):
            idx=s.SearchIndex(rows)
            self.assertEqual(idx.positions(["редкий"]),list(range(0,400*31,31)))
            self.assertEqual(idx._prefix[3],399*31+1)
            self.assertIsNone(idx._recent)
            self.assertEqual(idx.positions(["редкий","unit"],limit=18),list(range(0,18*31,31)))
            self.assertEqual(idx.positions(["редкий","unit"],limit=1700),list(range(0,1700*31,31)))
            self.assertEqual(idx.positions(["редкий","unit"],limit=400),list(range(0,400*31,31)))
            self.assertEqual(idx.positions(["редкий","unit","155000"]),[155000])
            self.assertEqual(idx.positions(["редкий","unit","155000","2"]),[])
            self.assertEqual(idx.positions(["unit"],limit=500),list(range(500)))
            self.assertEqual(s.budget.used,0)

    def test_refine_bounded_prefix_mixed_limits(self):
        rng=random.Random(301)
        rows=[f"row {i:06d} {'cyr' if i%3==0 else 'ru'}" for i in range(9001)]
        with patch.multiple(s,PAGE_PREFIX=1,PAGE_REUSE_MIN=0):
            for batch in (100,401,4096,65536):
                with patch.object(s,"PAGE_STEP",batch):
                    group=[rng.randrange(len(rows)) for _ in range(8901)]
                    idx=s.SearchIndex(rows).subset(group)
                    for q in (("row",),("row","0"),("row","0","cyr"),("row","cyr","01"),("row","cyr","01","27"),
                              ("row",),("ru",),("ru","4"),("ru","4","5"),("cyr",),("cyr","0","cyr")):
                        limit=rng.choice([1,50,399,400,401,571,1300])
                        expected=[i for i,k in enumerate(group) if all(t in rows[k] for t in q)]
                        self.assertEqual(idx.positions(q,limit),expected[:limit])
                        self.assertEqual(list(idx.iter_positions(q)),expected)

    def test_refine_prefix_tail_cancellation(self):
        with patch.object(s,"PAGE_PREFIX",8192):
            idx=s.SearchIndex(["x" if i%31==0 else "y" for i in range(85000)])
            self.assertEqual(len(idx.positions(["x"])),400)
            stop=False
            streams=idx.iter_positions(["x"],cancelled=lambda:stop)
            self.assertEqual(list(itertools.islice(streams,400)),list(range(0,400*31,31)))
            stop=True
            with self.assertRaises(InterruptedError):
                next(streams)
            self.assertEqual(s.budget.used,0)
            self.assertEqual(len(idx.positions(["x"],limit=500)),500)

    def test_completed_multi_chunk_sparse(self):
        with patch.multiple(s,PAGE_PREFIX=8192,PAGE_ACCUMULATE=True):
            for size,n in ((98306,65),(120000,399),(280000,0)):
                rows=["unit"]*size
                places=[size*(k+1)//(n+1) for k in range(n)]
                for k,pos in enumerate(places):
                    rows[pos]=f"unit {k} rare"
                idx=s.SearchIndex(rows)
                self.assertEqual(idx.positions(["rare"]),places)
                self.assertEqual(idx._recent[2],n)
                with patch.object(s,"_page",side_effect=AssertionError("unexpected full scan")):
                    for q in (("unit","rare"),("rare","unit","1")):
                        self.assertEqual(idx.positions(q),[p for p in places if all(t in rows[p] for t in q)])

    def test_reuse_after_prefix_splits(self):
        with patch.multiple(s,PAGE_PREFIX=8192,PAGE_ACCUMULATE=True):
            rows=[f"unit {i} {'rare' if i%31==0 else ''} {'x' if i%47==0 else ''}" for i in range(155003)]
            idx=s.SearchIndex(rows)
            self.assertEqual(idx.positions(["rare"]),list(range(0,400*31,31)))
            self.assertEqual(idx.positions(["rare","x"]),list(range(0,len(rows),31*47)))
            self.assertTrue(idx._recent)
            with patch.object(s,"_page",side_effect=AssertionError("unexpected scan")):
                self.assertEqual(idx.positions(["rare","x","unit","1"]),
                                 [i for i in range(0,len(rows),31*47) if "1" in rows[i]])

    def test_reuse_cancelled_tail(self):
        with patch.multiple(s,PAGE_PREFIX=8192,PAGE_ACCUMULATE=True):
            idx=s.SearchIndex(["rare"]*15+["unit"]*100000+["late rare"])
            cancelled=False
            gen=idx.iter_positions(["rare"],cancelled=lambda:cancelled)
            self.assertEqual(list(itertools.islice(gen,15)),list(range(15)))
            cancelled=True
            with self.assertRaises(InterruptedError):
                next(gen)
            self.assertIsNone(idx._recent)
            self.assertEqual(idx.positions(["rare","late"]),[100015])

    def test_refine_input_bounds(self):
        text=s.SearchIndex(["unit","юнит"])
        words=(c.c_char_p*1)(b"unit")
        bad=(s.U*1)(2)
        out=(s.U*400)()
        self.assertEqual(s._refine_page(text.rows,2,None,2,words,1,bad,1,out),-1)
        self.assertEqual(s._refine_page(text.rows,2,None,2,words,1,out,401,out),-1)
        self.assertEqual(s._rank(text.rows,2,None,2,words,17,8),0)
        self.assertEqual(s._rank(text.rows,2,None,2,words,1,257),0)
        self.assertEqual(s._refine(text.rows,2,None,2,words,1,out,out,3,1),0)
        self.assertEqual(s._refine(text.rows,2,bad,1,words,1,b"\x01",out,2,1),0)


class ConcurrentNativeCalls(unittest.TestCase):
    def test_stripes_overlap_between_callers(self):
        rows=[f"тест {i:06d} "+("unit" if i%13 else "rare") for i in range(67549)]
        index=s.SearchIndex(rows)
        subset=list(range(len(rows)-1,-1,-2))
        group=index.subset(subset)
        cases=[]
        for query in ("unit","absent","rare","005","тест","0407"):
            for collection,positions in ((index,range(len(rows))),(group,subset)):
                mask=bytes(int(query in rows[i]) for i in positions)
                top=[i for i,value in enumerate(mask) if value][:400]
                cases.append((query,collection,mask,top))
        def trial(n):
            query,idx,mask,top=cases[n%len(cases)]
            workers=(1,2,4,8,16)[n%5]
            self.assertEqual(idx.positions([query],workers=workers),top)
            self.assertEqual(idx.find([query],workers=workers),mask)
        with ThreadPoolExecutor(6) as pool:
            list(pool.map(trial,range(180)))

    def test_boundary_validation_in_parallel(self):
        n=20003
        rows=(c.c_char_p*n)(*([b"abc"]*n))
        words=(c.c_char_p*1)(b"missing")
        out=(c.c_uint*400)()
        mask=(c.c_ubyte*n)()
        for team in (1,2,4,8,16):
            for point in (0,15,n//3,n-1):
                rows[point]=None
                self.assertEqual(s._page(rows,n,None,n,words,1,out,400,0,team),-1)
                self.assertEqual(s._subset(rows,n,None,n,words,1,None,mask,team),0)
                rows[point]=b"abc"
