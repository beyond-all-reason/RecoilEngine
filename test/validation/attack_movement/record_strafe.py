# This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
"""Source in GDB when running the native reference with debug symbols."""
import os

import gdb


class RecordStrafeSide(gdb.Breakpoint):
    def stop(self):
        try:
            unit = gdb.parse_and_eval("this")
            if unit["unitDef"]["strafeToAttack"]:
                controller = gdb.parse_and_eval("dynamic_cast<CMobileCAI*>(this->commandAI)")
                if int(controller):
                    side = int(controller["moveDir"])
                    frame = int(gdb.parse_and_eval("gs->frameNum"))
                    print(frame, int(unit["id"]), side, file=output, flush=True)
        except Exception as error:
            # A Python exception alone only prints a GDB warning in batch mode.
            print("ERROR", error, file=output, flush=True)
            return True
        return False


output = open(os.environ["ATTACK_STRAFE_RECORD"], "x", encoding="ascii")
RecordStrafeSide("CUnit::PostInit")
