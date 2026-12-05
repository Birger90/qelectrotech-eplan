# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Python SDK for QElectroTech add-ons.

QElectroTech puts this package on PYTHONPATH when it starts a Python add-on,
so an add-on needs nothing installed to use it. Documentation:
dev_doc/addons/README.md and dev_doc/addons/tutorial.md.
"""
from .addon import Addon, Api, main
from .client import API, PROTOCOL, Client
from .errors import (Busy, ConnectionLost, InvalidParams, MethodNotFound,
                     NoProject, PermissionDenied, QetError)

__version__ = "1.1.0"   # follows the API version it describes (api.pyi)
__all__ = ["Addon", "Api", "Client", "main", "API", "PROTOCOL", "QetError", "Busy",
           "ConnectionLost", "InvalidParams", "MethodNotFound", "NoProject",
           "PermissionDenied"]
