import ctypes
from pathlib import Path
import unittest
from unittest.mock import patch,Mock
from contextlib import ExitStack

from warm_windows import WarmWindows,warm_order,menu_item
import modules as win


class ModulePreparation(unittest.TestCase):
    def setUp(self):
        self.now=0
        self.windows=[(1,self.title("Terrain"))]
        self.active=1
        self.commands=[]
        self.app=WarmWindows(81,Path("K:/Test/Demo.SC2Map"),"Terrain",clock=lambda:self.now)
        ctx=ExitStack()
        self.addCleanup(ctx.close)
        def owner(hwnd,p):
            ctypes.cast(p,ctypes.POINTER(win.w.DWORD))[0]=81
            return 7
        def post(hwnd,msg,item,value):
            self.commands.append((hwnd,msg,item,value))
            return True
        self.enabled=Mock(return_value=True)
        self.ready=Mock(return_value=True)
        self.patches=ctx.enter_context(patch.multiple(win,
            frames=lambda d,p:self.windows,active_frame=lambda h:h==self.active,
            responsive_document=self.ready,enabled=self.enabled,visible=lambda h:True,
            post=post,get_pid=owner,get_menu=lambda h:1,count=lambda m:1 if m==1 else 4,
            submenu=lambda m,i:2 if m==1 else 0,flags=lambda *a:0,command=lambda m,i:10+i,
            caption=lambda m,i:"Modules" if m==1 else ("UI","Triggers","Data","Terrain")[i]))

    def title(self,module):
        return f"{module} - [K:/Test/Demo.SC2Map] - StarCraft II Editor"

    def advance(self,allowed=True):
        self.app.tick(1,lambda h:allowed)
        self.now+=.5
        self.app.tick(1,lambda h:allowed)

    def test_exact_route_and_return(self):
        self.advance()
        self.advance()
        self.assertEqual(len(self.commands),1)
        for h,name in [(2,"UI"),(3,"Triggers"),(4,"Data"),(1,"Terrain")]:
            if h!=1:
                self.windows.append((h,self.title(name)))
            self.active=h
            self.advance()
        self.assertEqual(self.app.reason,"complete")
        self.assertEqual(self.app.completed,["Terrain","UI","Triggers","Data","Terrain"])
        self.assertEqual(self.commands,[(1,273,10,0),(2,273,11,0),(3,273,12,0),(4,273,13,0)])

    def test_shorter_settling_only_after_map_is_ready(self):
        self.app.tick(1,lambda _:True)
        self.now=.2
        self.app.tick(1,lambda _:True)
        self.assertFalse(self.commands)
        self.now=.4
        self.app.tick(1,lambda _:True)
        self.windows.append((2,self.title("UI")))
        self.active=2
        self.app.tick(1,lambda _:True)
        self.now+=.16
        self.ready.return_value=False
        self.app.tick(1,lambda _:True)
        self.assertEqual(len(self.commands),1)
        self.ready.return_value=True
        self.app.tick(1,lambda _:True)
        self.assertEqual(len(self.commands),2)

    def test_options(self):
        self.assertEqual(warm_order("Data","UI, Triggers, UI"),["UI","Triggers","Data"])
        self.assertEqual(warm_order("Data","Data"),[])
        with self.assertRaises(ValueError):
            warm_order("Data","Save")
        self.assertIsNone(menu_item(1,"Save"))

    def test_ambiguous_menu(self):
        with patch.object(win,"caption",side_effect=lambda m,i:"Модули" if m==1 else "UI"):
            self.advance()
            self.assertEqual(self.commands,[])
            self.assertEqual(self.app.reason,"unavailable")

    def test_second_map_or_changed_document(self):
        self.windows.append((2,self.title("UI").replace("/Test/","/Another/")))
        self.advance()
        self.assertEqual(self.commands,[])
        self.assertEqual(self.app.reason,"document-changed")

    def test_stop_before_dispatch(self):
        self.app.tick(1,lambda _:True)
        self.app.stop()
        self.advance()
        self.assertFalse(self.commands)

    def test_foreground_must_still_match(self):
        self.app.tick(1,lambda _:True)
        self.now=1.0
        self.app.tick(1,Mock(side_effect=[True,False]))
        self.assertFalse(self.commands)
        self.assertEqual(self.app.reason,"interrupted")

    def test_busy_window_does_not_need_consecutive_replies(self):
        self.ready.side_effect=[False,False,True,False]
        for _ in range(4):
            self.app.tick(1,lambda _:True)
            self.now+=.5
        self.assertEqual(self.ready.call_count,3)
        self.assertEqual(len(self.commands),1)

    def test_hung_window_is_not_retried(self):
        self.ready.return_value=False
        self.advance()
        self.now=301
        self.advance()
        self.assertEqual(self.app.reason,"timeout")
        self.assertFalse(self.commands)

    def test_stops_if_window_is_replaced_on_return(self):
        self.app=WarmWindows(81,Path("K:/Test/Demo.SC2Map"),"Terrain","UI",clock=lambda:self.now)
        self.advance()
        self.windows=[(2,self.title("UI"))]
        self.active=2
        self.advance()
        self.windows=[(3,self.title("Terrain"))]
        self.active=3
        self.advance()
        self.assertEqual(self.app.reason,"window-changed")

    def test_picker_returns_to_search_on_user_activity(self):
        from model_picker import Picker
        picker=Picker.__new__(Picker)
        picker.warm=self.app
        picker.window=None
        picker.button=Mock()
        picker.advance_warm(True)
        self.assertEqual(self.app.reason,"interrupted")
        self.assertIsNone(picker.warm)
        picker.button.configure.assert_called_once_with(text="Поиск…",command=picker.open)

    def test_switching_application_interrupts_later_steps(self):
        from model_picker import Picker
        picker=Picker.__new__(Picker)
        picker.warm=self.app
        picker.window=None
        picker.pid=self.app.pid
        picker.button=Mock()
        self.advance()
        with patch("model_picker.ui.foreground",return_value=9),patch("model_picker.ui.pid_of",return_value=90):
            picker.advance_warm(False)
        self.assertEqual(self.app.reason,"interrupted")
        self.assertEqual(len(self.commands),1)

    def test_change_mid_route(self):
        self.advance()
        self.windows.append((2,self.title("Data")))
        self.active=2
        self.advance()
        self.assertEqual(len(self.commands),1)
        self.assertEqual(self.app.reason,"module-changed")


class ResponseSummary(unittest.TestCase):
    def test_crossover_pairing(self):
        from bench_window_summary import paired
        def row(boost,seconds):
            code=32768 if boost else 16384
            return dict(boost=boost,seconds=seconds,
                        schedule=dict(original=16384,requested=code,during=code,after=16384))
        first=row(False,2)
        second=row(True,1)
        result=paired([first,second,row(True,5),row(False,4)])
        self.assertEqual(result["wins"],1)
        self.assertEqual(result["pairedSaving"],0)
        self.assertEqual(result["raw"],[(2,1),(4,5)])
        with self.assertRaises(ValueError):
            paired([second,second])
        with self.assertRaises(ValueError):
            paired([first])
        second["schedule"]["after"]=32768
        with self.assertRaises(ValueError):
            paired([first,second])


if __name__=="__main__":
    unittest.main()
