import copy
import unittest
from unittest.mock import patch
from pathlib import Path
import tempfile
import json

import bench018 as b


def fixture():
    samples=[dict(name=n,seconds=1.,check='priority-action' if i else 'stable-controls',
                  process=dict(pid=101,created=200),cycles=1000,evidence=[1,'ok'])
             for i,n in enumerate(['Text',*b.NAMES])]
    a=dict(variant='original',digest='fixture',editor=b.bench17.SUPPORTED,desktop='isolated-legacy',
           actions=False,modules=list(b.NAMES),cache='new',valid=True,complete=True,load=[2]*5,samples=samples)
    c=copy.deepcopy(a)
    for s in c['samples']:s['process']['pid']=102
    c.update(variant=b.VARIANT,library='example')
    return a,c


class Gates(unittest.TestCase):
    def test_host_instability_stops_before_launch(self):
        with tempfile.TemporaryDirectory() as d,patch.object(b,"host_events",return_value=[37,4101]), \
             patch.object(b.bench17,"digest",return_value="test"),patch.object(b,"run") as run, \
             patch.object(b,"Background") as load:
            load.return_value.failure=False
            load.return_value.samples=[2]
            target=Path(d)/"series"
            with self.assertRaises(RuntimeError):b.pilot(target,2,Path("empty"))
            run.assert_not_called()
            self.assertEqual(json.loads((target/"excluded-system.json").read_text()),[37,4101])
            with self.assertRaises(ValueError):b.review(target)

    def test_strict_actions(self):
        a,c=fixture()
        self.assertEqual(len(b.compare_actions(a,c)),3)
        for key,bad in (('cycles',0),('check','read-list'),('evidence',[2,'other'])):
            d=copy.deepcopy(c)
            d['samples'][1][key]=bad
            with self.assertRaises(ValueError):b.compare_actions(a,d)
        for key,bad in (('instrumented',True),('load',[5,8,7,26,6]),('valid',False)):
            with self.assertRaises(ValueError):b.compare_actions(a,dict(c,**{key:bad}))

    def test_regression_cannot_hide_behind_sum(self):
        a,c=fixture()
        for s,t in zip(c['samples'][1:],[.2,.3,1.01]):s['seconds']=t
        with tempfile.TemporaryDirectory() as d,patch.object(b.bench17,'digest',return_value='example'):
            f=Path(d)
            for name,data in [('a',a),('b',c)]:
                (f/name).mkdir()
                (f/name/'run.json').write_text(json.dumps(data))
            (f/'pairs.json').write_text('[["a","b"]]')
            log=f/'b/events.csv'
            log.write_text("0,trigger17-built,5,1\n0,layout17-built,8,2\n0,grid16-attached,1025,1\n")
            with self.assertRaisesRegex(ValueError,"fast paths"):b.review(f)
            log.write_text(log.read_text()+"1,trigger18-read,2,1\n1,layout18-read,5,0\n1,data18-font,2,3\n")
            result=b.review(f)
            self.assertFalse(result["no_observed_slowdown"])
            self.assertFalse(result['automatic'])
            self.assertTrue(result['windows'][2]['slower'])
            log.write_text('')
            with self.assertRaises(ValueError):b.review(f)
