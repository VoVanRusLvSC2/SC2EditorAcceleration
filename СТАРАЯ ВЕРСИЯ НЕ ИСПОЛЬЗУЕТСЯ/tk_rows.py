"""A single Tcl crossing for a page of ttk.Treeview value updates.

Only the procedure body is Tcl source. User text and widget identifiers are
arguments, including arbitrary Unicode, braces, newlines and literal dollars.
No eval, substitution of command text, or expansion of user values.
"""
import os

_FILL=("widget changes additions","""
    foreach {id values} $changes {
        $widget item $id -values $values
    }
    foreach {id values} $additions {
        $widget insert {} end -id $id -values $values
    }
""")

def apply(table,changes,additions):
    if (len(changes)+len(additions)>=16 and os.getenv("SC2_ACCEL_TK_BATCH","1")=="1"
            and isinstance(getattr(table,"_w",None),str)):
        table.tk.call("apply",_FILL,table._w,tuple(changes),tuple(additions))
        return
    for i in range(0,len(changes),2):
        table.item(changes[i],values=changes[i+1])
    for i in range(0,len(additions),2):
        table.insert("","end",iid=additions[i],values=additions[i+1])
