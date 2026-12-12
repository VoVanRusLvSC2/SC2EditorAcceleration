"""CPU-only V9 regression tests. No Editor process or 3D device."""
import ctypes as c
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import gc
import unittest
from unittest.mock import patch
import native
import core

class SearchTests(unittest.TestCase):
    def setUp(self):
        self.rows=["юнит/model/"+str(i)+(" большой" if i%7==0 else " мир") for i in range(134001)]
        self.index=native.SearchIndex(self.rows)

    def test_pool_lifetime_and_order(self):
        positions=[50013,0,50013,23,9,7]
        group=self.index.subset(positions)
        self.assertIs(group.rows,self.index.rows)
        del self.index
        gc.collect()
        self.assertEqual(group.find(["мир"]),bytes("мир" in self.rows[i] for i in positions))
        self.assertEqual(native.SearchIndex([]).subset([]).find(["a"]),bytearray())

    def test_complete_mask_and_widening(self):
        lib=core.Library.__new__(core.Library)
        lib.groups={"Все":(range(len(self.rows)),self.index)}
        import threading
        lib._query_context=threading.local()
        self.assertEqual(lib._search("ЮНИТ"),list(range(400)))
        self.assertEqual(lib._search("юнит\\model\\50020"),[50020])
        for query in ("мир", "юнит model мир", "юнит мир model/120", "большой", "", "model/5002"):
            expected=[i for i,row in enumerate(self.rows) if all(t in row for t in query.split())]
            self.assertEqual(lib._search(query),expected[:400])

    def test_full_and_group_chunks(self):
        positions=list(range(134000,0,-2))
        group=self.index.subset(positions)
        for obj,indices in ((group,positions),(self.index,range(len(self.rows)))):
            for terms in (["мир"],["мир","model/4"],["юнит","большой","model/1"],["нет"]):
                expected=bytes(all(t in self.rows[i] for t in terms) for i in indices)
                self.assertEqual(obj.find(terms,2,cancelled=lambda:False),expected)
            first=obj.find(["мир"])
            first[:]=bytes(len(first))
            self.assertGreater(sum(obj.find(["мир","model"])),0)

    def test_cancellation_between_chunks_is_not_cached(self):
        prior=self.index.find(["юнит"])
        version=self.index._previous
        seq=iter([False,False,True,True,True])
        with self.assertRaises(InterruptedError):
            self.index.find(["юнит","мир"],cancelled=lambda:next(seq))
        self.assertIs(version,self.index._previous)
        self.assertEqual(self.index.find(["юнит"]),prior)
        self.assertEqual(native.budget.used,0)

    def test_v8_dll_fallback(self):
        group=self.index.subset([10,14])
        with patch.object(native,"_subset",None):
            self.assertEqual(group.find(["мир"]),b"\x01\x00")
            self.assertEqual(group.find([]),b"\x01\x01")

    def test_invalid_indices(self):
        with self.assertRaises(ValueError):self.index.subset([len(self.rows)])
        bad=(native.U*1)(len(self.rows))
        words=(c.c_char_p*1)(b"a")
        out=(c.c_ubyte*1)()
        self.assertEqual(native._subset(self.index.rows,len(self.rows),bad,1,words,1,None,out,1),0)
        self.assertEqual(native._subset(self.index.rows,0,None,1,words,1,None,out,1),0)

    def test_concurrent_queries(self):
        terms=[["мир"],["мир","юнит"],["model/4"],["model/45"]]*3
        with ThreadPoolExecutor(2) as pool:
            result=list(pool.map(lambda ts:self.index.find(ts,1),terms))
        for ts,hits in zip(terms,result):
            self.assertEqual(hits,bytes(all(t in row for t in ts) for row in self.rows))

class CatalogStartup(unittest.TestCase):
    def test_scoped_startup_retry(self):
        import catalog_launch as launch
        from unittest.mock import MagicMock
        import win32event
        for code,alive,count in [(87,True,2),(87,False,1),(5,True,1)]:
            proc,thread,dll,user=[MagicMock() for _ in range(4)]
            user.SetWindowsHookExW.side_effect=[0,77]
            user.WaitForInputIdle.return_value=0
            status=win32event.WAIT_TIMEOUT if alive else 0
            with patch.object(launch,"compatibility",return_value="compatible"), \
                 patch.object(launch.c,"WinDLL",side_effect=[dll,user]), \
                 patch.object(launch.c,"get_last_error",return_value=code), \
                 patch("win32event.WaitForSingleObject",return_value=status), \
                 patch("win32process.CreateProcess",return_value=(proc,thread,56,64)) as start:
                with launch.start_editor(["Dummy.exe"]) as pid:self.assertEqual(pid,56)
                start.assert_called_once()
                self.assertEqual(user.SetWindowsHookExW.call_count,count)
                for call in user.SetWindowsHookExW.call_args_list:self.assertEqual(call.args[-1],64)
                self.assertEqual(user.UnhookWindowsHookEx.call_count,count-1)
                thread.Close.assert_called_once()
                proc.Close.assert_called_once()

if __name__=="__main__":
    unittest.main()
