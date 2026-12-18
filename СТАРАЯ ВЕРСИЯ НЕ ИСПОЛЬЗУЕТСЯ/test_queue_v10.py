import unittest
from concurrent.futures import Future, ThreadPoolExecutor
from component_queue import ordered_components


class RecordingPool:
    def __init__(self):
        self.items = []

    def submit(self, fn, name):
        f = Future()
        self.items.append(f)
        if name == 0:
            try:
                f.set_result(fn(name))
            except Exception as exc:
                f.set_exception(exc)
        return f


class ComponentQueueTest(unittest.TestCase):
    def test_exact_order_and_multiplicity(self):
        names = [3,0,1,7,9,2,2,0,0,3]
        with ThreadPoolExecutor(max_workers=4) as pool:
            for n in (0,1,3,7,10,15):
                self.assertEqual(list(ordered_components(pool,str,names,n)), list(map(str,names)))
                self.assertEqual(list(ordered_components(pool,str,[],n)), [])

    def test_late_generation_change_is_bounded(self):
        pool = RecordingPool()
        stop = False
        sequence = ordered_components(pool,str,range(50000),8,lambda: stop)
        self.assertEqual(next(sequence),"0")
        stop = True
        with self.assertRaises(InterruptedError):
            next(sequence)
        self.assertEqual(len(pool.items),8)
        self.assertTrue(all(f.cancelled() for f in pool.items[1:]))

    def test_cancel_before_first_task(self):
        pool = RecordingPool()
        with self.assertRaises(InterruptedError):
            list(ordered_components(pool,str,range(100),8,lambda: True))
        self.assertFalse(pool.items)

    def test_first_error_and_queued_tasks(self):
        pool = RecordingPool()
        with self.assertRaises(ZeroDivisionError):
            list(ordered_components(pool,lambda x: 1//x,range(50000),16))
        self.assertEqual(len(pool.items),16)
        self.assertTrue(all(f.cancelled() for f in pool.items[1:]))

    def test_close_releases_pending_references(self):
        pool = RecordingPool()
        sequence = ordered_components(pool,str,range(1000),4)
        self.assertEqual(next(sequence),"0")
        sequence.close()
        self.assertTrue(all(f.cancelled() for f in pool.items[1:]))
