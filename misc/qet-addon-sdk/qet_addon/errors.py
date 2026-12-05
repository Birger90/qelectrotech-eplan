# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Errors a call to QElectroTech can end with (codes: dev_doc/addons/protocol.md)."""

PARSE_ERROR = -32700
INVALID_REQUEST = -32600
METHOD_NOT_FOUND = -32601
INVALID_PARAMS = -32602
INTERNAL_ERROR = -32603
UNAUTHENTICATED = -32001
PERMISSION_DENIED = -32002
BUSY = -32003
NO_PROJECT = -32004
NO_TRANSACTION = -32005
CALL_FAILED = -32006
UNSUPPORTED = -32007
OVERLOADED = -32008


class QetError(Exception):
    """An error answer from QElectroTech."""

    def __init__(self, code, message, data=None):
        super().__init__(f"{message} ({code})")
        self.code = code
        self.message = message
        self.data = data


class ConnectionLost(QetError):
    """QElectroTech closed the connection (it quit, or refused us)."""

    def __init__(self, message="the connection to QElectroTech is closed"):
        super().__init__(INTERNAL_ERROR, message)


class PermissionDenied(QetError):
    pass


class Busy(QetError):
    """QElectroTech cannot change the project now (dialog open, another add-on)."""


class NoProject(QetError):
    pass


class MethodNotFound(QetError):
    pass


class InvalidParams(QetError):
    pass


_BY_CODE = {
    PERMISSION_DENIED: PermissionDenied,
    BUSY: Busy,
    NO_PROJECT: NoProject,
    METHOD_NOT_FOUND: MethodNotFound,
    INVALID_PARAMS: InvalidParams,
}


def from_error(error):
    """The exception for a JSON-RPC error object."""
    code = int(error.get("code", INTERNAL_ERROR))
    cls = _BY_CODE.get(code, QetError)
    return cls(code, error.get("message", "error"), error.get("data"))
