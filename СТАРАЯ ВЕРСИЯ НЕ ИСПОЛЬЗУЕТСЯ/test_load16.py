from unittest import TestCase
from unittest.mock import patch
import compare13
import compare_windows
import load16


class LoadChecks(TestCase):
    def record(self, values):
        background = load16.Background()
        background.samples = values
        return background

    def test_idle_and_editor_cpu_subtracted(self):
        self.assertEqual(load16.other_cpu((1000,100),(2000,600),350),15)
        self.assertEqual(load16.other_cpu((0,0),(100,87),15),0)
        with self.assertRaises(ValueError):
            load16.other_cpu((1000,500),(1025,490),0)

    def test_exclude_peak(self):
        self.assertTrue(self.record([10,25]).valid)
        self.assertFalse(self.record([10,26,10]).valid)
        self.assertFalse(self.record([30,5]).valid)
        self.assertFalse(self.record([5]).valid)

    def test_intervals(self):
        with patch.object(load16.time,"sleep"), patch.object(load16,"system_ticks",
                side_effect=[(0,0),(100,95),(200,140),(300,220),(400,260)]), \
                patch.object(load16,"process_ticks",side_effect=[(1,45),(1,50),(2,51)]):
            b=load16.Background()
            b.before()
            b.attach(10)
            b.checkpoint()
            b.checkpoint()
            self.assertEqual(b.samples, [5,10,15])
            self.assertTrue(b.valid)
            b.checkpoint()
            self.assertFalse(b.valid)

    def test_unavailable(self):
        with patch.object(load16,"system_ticks",side_effect=OSError):
            b=load16.Background()
            b.before()
            self.assertFalse(b.valid)
            self.assertIn("неизвестна",b.summary())

    def test_report_keeps_raw_values(self):
        loads=[self.record([5,12]) for _ in range(4)]
        loads[1].samples.append(28)
        times=[900,500,40,120]
        report=compare13.report("UI",times,loads)
        self.assertIn("3.00×",report)
        self.assertIn("500",report)
        self.assertIn("пара исключена",report)
        runs=[]
        for t,load in zip(times,loads):
            run=compare_windows.Series(None,None)
            run.values.update(UI=t,status="complete")
            run.background=load
            runs.append(run)
        text=compare_windows.render(runs)
        self.assertIn("UI | 120.0 | 40.0 | 3.00 | 1",text)
        runs[3].values["status"]="interrupted"
        self.assertIn("UI | нет сопоставимой пары",compare_windows.render(runs))
