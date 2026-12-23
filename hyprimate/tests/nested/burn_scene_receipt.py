import dbus.mainloop.glib
from gi.repository import GLib

dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
import os
from pathlib import Path
import sys

import dbus.service


class SceneReceipt(dbus.service.Object):
    @dbus.service.method('org.hyprimate.BurnEvidence', in_signature='s', out_signature='')
    def Publish(self, payload):
        # This is a private fixture service on an isolated bus, not a host service.
        target = Path(sys.argv[1])
        temporary = target.with_suffix(target.suffix + '.tmp')
        temporary.write_text(str(payload))
        os.replace(temporary, target)
        loop.quit()


loop = GLib.MainLoop()
bus = dbus.SessionBus(private=True)
name = dbus.service.BusName('org.hyprimate.BurnEvidence', bus)
receipt = SceneReceipt(bus, '/org/hyprimate/BurnEvidence')
GLib.timeout_add_seconds(5, lambda: loop.quit() or False)
loop.run()
