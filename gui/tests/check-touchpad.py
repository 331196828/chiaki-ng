#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
"""Run the offscreen bridge controls and touchpad checks without linking the GUI.

Requires Qt 6 Quick, Test, moc and the QtQuick Layouts and Controls/Material QML modules.
Run with: python3 gui/tests/check-touchpad.py <configured CMake build directory>
"""

from pathlib import Path
import os
import shlex
import subprocess
import sys
import tempfile


def between(source, start, end):
    first = source.index(start)
    return source[first:source.index(end, first)]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    root = Path(__file__).resolve().parents[2]
    build = Path(sys.argv[1]).resolve()
    gui = root / "gui"
    lib = root / "lib"
    session = (gui / "src/streamsession.cpp").read_text()
    window = (gui / "src/qmlmainwindow.cpp").read_text()
    header = (gui / "include/streamsession.h").read_text()
    window_header = (gui / "include/qmlmainwindow.h").read_text()
    qml = (gui / "src/qml/StreamView.qml").read_text()
    main_view = (gui / "src/qml/Main.qml").read_text()
    tests = (gui / "tests/touchpad-window.cpp").read_text()
    event = between(window, "bool QmlMainWindow::event(", "    case QEvent::Close:")
    key_cases = between(event, "    case QEvent::KeyPress:", "    case QEvent::TouchCancel:")
    implementations = "".join([
        between(session, "void StreamSession::PressBridgeButton(", "void StreamSession::StartTouchpadPress()"),
        between(session, "void StreamSession::StartTouchpadPress()", "void StreamSession::HandleMousePressEvent"),
        between(session, "void StreamSession::BlockInput(", "void StreamSession::InitAudio("),
        between(window, "void QmlMainWindow::grabInput(", "void QmlMainWindow::requestOverlayUpdate()"),
        event.replace(key_cases, "") + "    default: break;\n    }\n    return pointer_result(QWindow::event(event));\n}\n",
    ])
    tests = tests.replace("/* TOUCHPAD_FIELDS */", between(
        header, "\t\tChiakiControllerState long_press_state;", "\t\tQMap<int, uint8_t> touch_tracker;"))
    tests = tests.replace("/* INPUT_GRAB_FIELDS */", between(
        window_header, "    struct InputGrab {", "    int dropped_frames"))
    tests = tests.replace("/* BRIDGE_POINTER_METHODS */", between(
        window_header, "    void initBridgePointerUi();", "    bool throttleFramePresentation"))
    tests = tests.replace("/* BRIDGE_BUTTON_API */", between(
        header, "\t\tenum class BridgeButton", "\t\tQString GetBridgeHost()"))
    timer = between(session, "\tchiaki_controller_state_set_idle(&long_press_state);", "\ttouch_tracker=")
    tests = tests.replace("/* TOUCHPAD_TIMER */", timer.replace("connect_info.settings->GetTouchpadLongPressMs()", "400"))
    tests = tests.replace("/* IMPLEMENTATIONS */", implementations)
    tests = tests.replace("/* CURRENT_BRIDGE_CONTROLS */", between(
        main_view, "    readonly property Item bridgeControls:", "    readonly property bool preferSeparate"))
    tests = tests.replace("/* BRIDGE_PANE */", between(
        qml, "    readonly property bool bridgeSession:", "    readonly property var hostWindow:")
        .replace("Chiaki.", "testChiaki."))
    tests = tests.replace("/* BRIDGE_DISABLED_LABELS */", between(
        qml, "            Label {\n                id: audioVideoDisabledTitleLabel",
        "            Label {\n                id: errorTitleLabel")
        .replace("Chiaki.", "testChiaki."))
    tests = tests.replace("/* MENU_CONTROLLER */", between(
        qml, "    QtObject {\n        id: menuController", "    Rectangle {\n        id: loadingView")
        .replace("Chiaki.window.", "testWindow."))
    tests = tests.replace("/* MENU_VIEW */", between(
        qml, "    Item {\n        id: menuView", "    StreamMenuWindow {"))
    error_label = between(qml, "            Label {\n                id: errorTitleLabel",
                         "            Label {\n                id: errorTextLabel")
    tests = tests.replace("/* ERROR_TITLE */", error_label.replace("Chiaki.window.", "testWindow."))

    includes = [f"-I{path}" for path in (lib / "include", build / "lib/include", gui / "include")]
    qt = shlex.split(subprocess.check_output(
        ["pkg-config", "--cflags", "--libs", "Qt6Quick", "Qt6Test"], text=True))
    qt_libexec = subprocess.check_output(
        ["pkg-config", "--variable=libexecdir", "Qt6Core"], text=True).strip()
    moc = os.environ.get("QT_MOC", str(Path(qt_libexec) / "moc"))
    with tempfile.TemporaryDirectory(prefix="chiaki-touchpad-") as directory:
        directory = Path(directory)
        objects = []
        for name in ("controller", "feedback", "feedbacksender", "log", "session", "thread"):
            obj = directory / f"{name}.o"
            subprocess.run([os.environ.get("CC", "cc"), "-ffunction-sections", "-fdata-sections",
                            *includes, "-c", lib / "src" / f"{name}.c", "-o", obj], check=True)
            objects.append(obj)
        src = directory / "touchpad.cpp"
        src.write_text(tests)
        subprocess.run([moc, src, "-o", directory / "touchpad.moc"], check=True)
        binary = directory / "touchpad"
        subprocess.run([os.environ.get("CXX", "c++"), "-fPIC", "-std=c++17", '-DCHIAKI_VERSION="test"',
                        *includes, src, gui / "src/sessionlog.cpp",
                        *objects, *qt, "-Wl,--gc-sections", "-pthread", "-o", binary], check=True)
        subprocess.run([binary], check=True, env={**os.environ, "QT_QPA_PLATFORM": "offscreen",
                                                   "QT_QUICK_BACKEND": "software",
                                                   "XDG_CACHE_HOME": str(directory / "cache"),
                                                   "XDG_DATA_HOME": str(directory / "data")})


if __name__ == "__main__":
    main()
