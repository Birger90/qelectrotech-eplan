# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Hello world: the smallest add-on. QElectroTech starts it for the command
"hello"; it reads the project through the API, says what it found and ends."""
from qet_addon import Addon

addon = Addon()


@addon.command("hello")
def hello(ctx):
    folios = addon.api.folioCount()
    elements = sum(addon.api.elementCount(i) for i in range(folios))
    title = addon.api.projectTitle() or ctx.get("projectPath") or "the project"
    addon.notify(f"Hello! {title} has {folios} folios and {elements} elements.")
    return {"folios": folios, "elements": elements}


raise SystemExit(addon.run())
