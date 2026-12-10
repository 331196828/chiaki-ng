// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
// Built by check-touchpad.py using the window and session methods under test.
#include <QGuiApplication>
#include <QCursor>
#include <QDir>
#include <QFile>
#include <QLineF>
#include <QLoggingCategory>
#include <QMetaEnum>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQueue>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlProperty>
#include <QTest>
#include <QTimer>
#include <algorithm>
#include <cassert>
#include <iterator>
#include <memory>
#include <optional>

#include "bridgecontrollerselection.h"
#include <chiaki/session.h>

Q_LOGGING_CATEGORY(chiakiGui, "chiaki.gui", QtInfoMsg)

constexpr bool TouchpadDiagnosticsEnabled = true;
void AppendTouchpadDiagnostic(const QString &message);
QString GetLogBaseDir();

struct Controller
{
    bool IsConnected() const { return true; }
    int GetDeviceID() const { return 1; }
    QString GetGUIDString() const { return QStringLiteral("test-controller"); }
    QString GetName() const { return QStringLiteral("Test controller"); }
    ChiakiControllerState GetState() const { return state; }
    ChiakiControllerState state;
};

class StreamSession : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool veyraBridge READ IsVeyraBridge CONSTANT)
    Q_PROPERTY(bool connected READ IsConnected NOTIFY ConnectedChanged)
    Q_PROPERTY(QString bridgeHost MEMBER bridge_host CONSTANT)
    Q_PROPERTY(QString bridgeInputStatus MEMBER bridge_input_status NOTIFY BridgeInputStatusChanged)

public:
    explicit StreamSession(bool bridge) : veyra_bridge(bridge)
    {
        /* TOUCHPAD_TIMER */
        chiaki_controller_state_set_idle(&keyboard_state);
        chiaki_controller_state_set_idle(&touch_state);
        chiaki_controller_state_set_idle(&dpad_touch_state);
        chiaki_controller_state_set_idle(&session.controller_state);
        auto &connection = session.stream_connection;
        assert(chiaki_mutex_init(&connection.feedback_sender_mutex, false) == CHIAKI_ERR_SUCCESS);
        // Exercise the real history encoder and inspect its send queue without a network thread.
        auto &sender = connection.feedback_sender;
        assert(chiaki_mutex_init(&sender.state_mutex, false) == CHIAKI_ERR_SUCCESS);
        assert(chiaki_cond_init(&sender.state_cond) == CHIAKI_ERR_SUCCESS);
        assert(chiaki_feedback_history_buffer_init(&sender.history_buf, 16) == CHIAKI_ERR_SUCCESS);
        chiaki_controller_state_set_idle(&sender.controller_state_history_prev);
        chiaki_controller_state_set_idle(&sender.controller_state);
        chiaki_log_init(&log, 0, nullptr, nullptr);
        sender.log = &log;
        connection.feedback_sender_active = true;
    }

    ~StreamSession()
    {
        auto &connection = session.stream_connection;
        auto &sender = connection.feedback_sender;
        chiaki_feedback_history_buffer_fini(&sender.history_buf);
        chiaki_cond_fini(&sender.state_cond);
        chiaki_mutex_fini(&sender.state_mutex);
        chiaki_mutex_fini(&connection.feedback_sender_mutex);
    }

    bool IsVeyraBridge() const { return veyra_bridge; }
    bool IsConnected() const { return connected; }
    void SetConnected(bool value) { connected = value; emit ConnectedChanged(); }
    /* BRIDGE_BUTTON_API */
    ChiakiLog *GetChiakiLog() { return &log; }
    void BlockInput(bool block);
    void HandleMouseMoveEvent(QMouseEvent *, qreal, qreal) { ++legacy_mouse_events; }
    void HandleMousePressEvent(QMouseEvent *) { ++legacy_mouse_events; }
    void HandleMouseReleaseEvent(QMouseEvent *) { ++legacy_mouse_events; }
    void HandleTouchEvent(QTouchEvent *, qreal, qreal) {}
    void HandleDpadTouchEvent(ChiakiControllerState *) { assert(false); }
    void StartTouchpadPress();
    void StopTouchpadPress();
    void CancelTouchpadPress();
    bool SuppressBridgeTouchpadMouse(QMouseEvent *);
    bool HandleBridgeTouchpadPointerEvent(QEvent *, qreal, qreal);
    QPoint BridgeTouchpadPosition(const QPointF &) const;
    void BeginBridgeTouchpadContact(int, const QPointF &);
    void MoveBridgeTouchpadContact(int, const QPointF &);
    void ReleaseBridgeTouchpadContact(int);
    void StartQueuedBridgeTouchpadTap();
    void AdvanceBridgeTouchpadTap();
    bool HandleTouchpadPointerEvent(QEvent *, qreal, qreal, bool);
    void SendFeedbackState();

    const bool veyra_bridge;
    bool connected = false;
    const QString bridge_host = QStringLiteral("Test PlayStation");
    uint32_t bridge_button_pulses = 0;
    ChiakiSession session = {};
    ChiakiLog log = {};
    int veyra_controller_id = -1;
    QString veyra_controller_guid, bridge_input_status;
    QMap<int, Controller *> controllers;
    int legacy_mouse_events = 0;
    int input_block = 0;
    int dpad_touch_shortcut1 = 0, dpad_touch_shortcut2 = 0;
    int dpad_touch_shortcut3 = 0, dpad_touch_shortcut4 = 0;
    int dpad_touch_increment = 0, dpad_touch_id = -1;
    bool dpad_regular_touch_switched = false, dpad_regular = true;
    QTimer *dpad_touch_stop_timer = nullptr;
    ChiakiControllerState keyboard_state, touch_state, dpad_touch_state;
    const float PS_TOUCHPAD_MAX_X = 1919, PS_TOUCHPAD_MAX_Y = 1079;
    static constexpr int NEW_DPAD_TOUCH_INTERVAL_MS = 400;
    /* TOUCHPAD_FIELDS */

signals:
    void ConnectedChanged();
    void BridgeInputStatusChanged();
};

class QuickWindow : public QQuickWindow
{
public:
    int pointer_events = 0;
    bool dispatch_pointer_events = false;

    bool event(QEvent *event) override
    {
        if (event->isPointerEvent()) {
            if (event->type() != QEvent::MouseMove)
                ++pointer_events;
            if (!dispatch_pointer_events) {
                event->ignore();
                return true;
            }
        }
        return QQuickWindow::event(event);
    }
};

class QmlMainWindow : public QWindow
{
    Q_OBJECT
    Q_PROPERTY(bool bridgeControlsShown READ bridgeControlsShown NOTIFY bridgeControlsShownChanged)

public:
    struct Settings {
        bool hide_cursor = true;
        bool GetFullscreenDoubleClickEnabled() const { return true; }
        bool GetHideCursor() const { return hide_cursor; }
    };
    Settings settings_storage;
    Settings *settings = &settings_storage;
    StreamSession *session = nullptr;
    QuickWindow quick_storage;
    QuickWindow *quick_window = &quick_storage;
    QQuickItem *quick_item = nullptr;
    /* INPUT_GRAB_FIELDS */
    bool has_video = false;
    int fullscreen_toggles = 0;
    void fullscreenTime() { ++fullscreen_toggles; }
    void normalTime() { ++fullscreen_toggles; }
    void grabInput(QObject *owner, QQuickItem *focus_item);
    void releaseInput(QObject *owner);
    bool bridgeControlsShown() const { return bridge_controls_shown; }
    Q_INVOKABLE void recenterBridgeCursor(const QString &reason);
    /* BRIDGE_POINTER_METHODS */
    bool event(QEvent *event) override;

signals:
    void bridgeControlsShownChanged();
};

/* IMPLEMENTATIONS */

constexpr QPoint start(250, 250);
constexpr QPoint moved(500, 250);

void send_mouse(QWindow &window, QEvent::Type type, QPoint position, Qt::MouseEventSource source)
{
    const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    const auto buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, position, position, position, button, buttons, Qt::NoModifier, source);
    QCoreApplication::sendEvent(&window, &event);
}

const uint8_t *history_event(StreamSession &session, size_t offset)
{
    const auto &sender = session.session.stream_connection.feedback_sender;
    assert(offset < sender.history_packet_len);
    const auto index = (sender.history_packet_begin + offset) % CHIAKI_FEEDBACK_HISTORY_PACKET_QUEUE_SIZE;
    return sender.history_packets[index]; // The newest event is first in each packet.
}

void expect_touch(StreamSession &session, int x, uint32_t buttons = 0)
{
    const auto &state = session.session.controller_state;
    assert(state.buttons == buttons);
    assert(state.touches[0].id >= 0 && state.touches[1].id == -1);
    assert(state.touches[0].x == x && state.touches[0].y == 539);
}

void expect_released(StreamSession &session, uint32_t other_buttons = 0)
{
    const auto &state = session.session.controller_state;
    assert(state.buttons == other_buttons);
    assert(state.touches[0].id == -1 && state.touches[1].id == -1);
    assert(!session.long_press_timer.isActive());
}

void expect_tap_finished(StreamSession &session, int x)
{
    expect_touch(session, x, CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
    assert(QTest::qWaitFor([&] { return !session.bridge_tap_timer.isActive(); }, 500));
    expect_released(session);
}

void check_overlay_grabs(QmlMainWindow &window, QQmlEngine &engine)
{
    QQmlComponent fixture(&engine);
    fixture.setData(R"qml(
import QtQuick
import QtQuick.Controls
Item {
    id: view
    width: 1000; height: 500
    property int grabs: 0
    property int streamMenuHeight: 200
    property bool useSeparateMenuWindow: false
    property alias menu: menuController
    property alias errorText: errorTitleLabel.text
    Item { id: spinner }
    QtObject {
        id: testWindow
        function grabInput(owner, item) { view.grabs++; }
        function releaseInput(owner) { if (view.grabs > 0) view.grabs--; }
    }
    function updateOverlayInteractionActive() {}
    Component {
        id: menuContentComponent
        Item { property Item initialFocusItem: null }
    }
    /* MENU_CONTROLLER */
    /* MENU_VIEW */
    /* ERROR_TITLE */
}
)qml", QUrl("file:///touchpad-overlay-fixture.qml"));
    if (!fixture.isReady())
        qFatal("%s", qPrintable(fixture.errorString()));
    std::unique_ptr<QObject> view(fixture.create());
    assert(view);
    auto *item = qobject_cast<QQuickItem *>(view.get());
    item->setParentItem(window.quick_window->contentItem());
    auto *menu = view->property("menu").value<QObject *>();
    assert(QMetaObject::invokeMethod(menu, "toggle"));
    assert(view->property("grabs").toInt() == 1);
    item->setVisible(false);
    item->setVisible(true);
    assert(QMetaObject::invokeMethod(menu, "close"));
    assert(view->property("grabs").toInt() == 0);
    qInfo("PASS showing an open menu again does not leave input grabbed");

    menu->setProperty("closing", true);
    menu->setProperty("lastToggleTime", 0);
    assert(QMetaObject::invokeMethod(menu, "toggle"));
    assert(!menu->property("open").toBool());
    assert(view->property("grabs").toInt() == 0);
    qInfo("PASS the menu cannot leave a second grab during its close animation");

    view->setProperty("errorText", "Test error");
    assert(view->property("grabs").toInt() == 1);
    view->setProperty("errorText", "");
    assert(view->property("grabs").toInt() == 0);
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, start);
    expect_touch(*window.session, 479);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, start);
    expect_tap_finished(*window.session, 479);
    qInfo("PASS clearing an error restores desktop touchpad input");
}

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    const auto log_dir = GetLogBaseDir();
    assert(!log_dir.isEmpty());
    QFile trace(QDir(log_dir).filePath(QStringLiteral("veyra-touchpad.log")));
    assert(trace.open(QIODevice::WriteOnly));
    trace.write("earlier run\n");
    trace.close();
    QmlMainWindow window;
    window.initBridgePointerUi();
    window.resize(1000, 500);
    window.show();
    application.processEvents();
    StreamSession bridge(true);
    window.session = &bridge;

    Controller xbox;
    chiaki_controller_state_set_idle(&xbox.state);
    xbox.state.buttons = CHIAKI_CONTROLLER_BUTTON_OPTIONS;
    bridge.controllers.insert(xbox.GetDeviceID(), &xbox);
    bridge.BlockInput(false);
    assert(bridge.input_block == 0);
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, start);
    expect_touch(bridge, 479, xbox.state.buttons);
    assert(!bridge.long_press_timer.isActive());
    assert(history_event(bridge, 1)[0] == 0xd0);
    QTest::mouseMove(&window, moved);
    expect_touch(bridge, 959, xbox.state.buttons);
    assert(history_event(bridge, 2)[0] == 0xd0);
    assert(history_event(bridge, 2)[2] == (959 >> 4));
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, moved);
    expect_released(bridge, xbox.state.buttons);
    assert(history_event(bridge, 3)[0] == 0xc0);
    assert(window.quick_window->pointer_events == 0);
    qInfo("PASS desktop mouse sends immediate touch, drag and release history with OPTIONS preserved");

    bridge.controllers.clear();
    QMouseEvent dbl_click(QEvent::MouseButtonDblClick, start, start, start,
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &dbl_click);
    expect_touch(bridge, 479);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, start);
    expect_tap_finished(bridge, 479);
    assert(window.fullscreen_toggles == 0);
    qInfo("PASS bridge double-click starts a touch without a selected controller");

    auto *device = QTest::createTouchDevice();
    const int before_touch_qml_events = window.quick_window->pointer_events;
    QTest::touchEvent(&window, device).press(0, start).commit();
    expect_touch(bridge, 479);
    auto &sender = bridge.session.stream_connection.feedback_sender;
    const auto sequence = sender.history_seq_num;
    send_mouse(window, QEvent::MouseButtonPress, start, Qt::MouseEventSynthesizedByQt);
    send_mouse(window, QEvent::MouseMove, moved, Qt::MouseEventSynthesizedByQt);
    assert(sender.history_seq_num == sequence);
    expect_touch(bridge, 479);
    QTest::touchEvent(&window, device).move(0, moved).commit();
    expect_touch(bridge, 959);
    QTest::touchEvent(&window, device).release(0, moved).commit();
    expect_released(bridge);
    const auto after_touch = sender.history_seq_num;
    send_mouse(window, QEvent::MouseButtonRelease, moved, Qt::MouseEventSynthesizedByQt);
    assert(sender.history_seq_num == after_touch);
    send_mouse(window, QEvent::MouseButtonPress, start, Qt::MouseEventSynthesizedBySystem);
    send_mouse(window, QEvent::MouseButtonRelease, start, Qt::MouseEventSynthesizedBySystem);
    assert(sender.history_seq_num == after_touch);
    assert(window.quick_window->pointer_events == before_touch_qml_events);
    qInfo("PASS real touch and its synthesized press, drag and release produce one gesture");

    QTest::touchEvent(&window, device).press(0, start).commit();
    expect_touch(bridge, 479);
    QTest::qWait(92);
    const QPoint tap_end = start + QPoint(21, 0);
    const size_t tap_offset = sender.history_packet_len;
    QElapsedTimer click_length;
    click_length.start();
    QTest::touchEvent(&window, device).release(0, tap_end).commit();
    assert(history_event(bridge, tap_offset)[0] == 0xd0);
    assert(history_event(bridge, tap_offset + 1)[1] == 0xb1);
    const auto before_delayed_click = sender.history_seq_num;
    send_mouse(window, QEvent::MouseButtonPress, start, Qt::MouseEventSynthesizedBySystem);
    send_mouse(window, QEvent::MouseButtonRelease, start, Qt::MouseEventSynthesizedBySystem);
    assert(sender.history_seq_num == before_delayed_click);
    assert(window.quick_window->pointer_events == before_touch_qml_events);
    expect_touch(bridge, 520, CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
    assert(QTest::qWaitFor([&] {
        return !(bridge.session.controller_state.buttons & CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
    }, 500));
    assert(click_length.elapsed() >= 100);
    expect_released(bridge);
    assert(history_event(bridge, tap_offset + 2)[1] == 0x91);
    assert(history_event(bridge, tap_offset + 3)[0] == 0xc0);
    assert(QTest::qWaitFor([&] { return !bridge.bridge_tap_timer.isActive(); }, 500));
    qInfo("PASS a 92 ms touch with slight drift holds the click for 100 ms and suppresses the compatibility click");

    QTest::touchEvent(&window, device).press(0, start).commit();
    expect_touch(bridge, 479);
    QTest::qWait(430);
    expect_touch(bridge, 479, CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
    QTest::qWait(120);
    expect_touch(bridge, 479, CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
    QTest::touchEvent(&window, device).move(0, moved).commit();
    expect_touch(bridge, 959, CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
    QTest::touchEvent(&window, device).release(0, moved).commit();
    expect_released(bridge);
    qInfo("PASS bridge long press holds the click through movement until release");

    const auto &state = bridge.session.controller_state;
    QTest::touchEvent(&window, device).press(0, start).commit();
    const auto first_id = state.touches[0].id;
    QTest::touchEvent(&window, device).stationary(0).press(1, moved).commit();
    const auto second_id = state.touches[1].id;
    assert(first_id >= 0 && second_id >= 0 && first_id != second_id);
    QTest::touchEvent(&window, device).move(0, start + QPoint(1, -25)).move(1, moved + QPoint(100, 30)).commit();
    assert(state.touches[0].id == first_id && state.touches[0].y == 485);
    assert(state.touches[1].id == second_id && state.touches[1].x == 1151 && state.touches[1].y == 604);
    QTest::touchEvent(&window, device).release(0, start).stationary(1).commit();
    assert(state.touches[0].id == -1 && state.touches[1].id == second_id);
    QTest::touchEvent(&window, device).release(1, moved).commit();
    expect_released(bridge);
    assert(!bridge.bridge_tap_timer.isActive());
    qInfo("PASS two fingers move independently and either can lift without clicking or releasing the other");

    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, start);
    const auto tap_id = state.touches[0].id;
    auto packet_offset = sender.history_packet_len;
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, moved);
    const auto swipe_id = state.touches[0].id;
    assert(tap_id >= 0 && swipe_id >= 0 && tap_id != swipe_id && state.touches[1].id == tap_id);
    assert(sender.history_packet_len == packet_offset + 1);
    assert(history_event(bridge, packet_offset)[0] == 0xd0 && history_event(bridge, packet_offset)[1] == swipe_id);
    QTest::mouseMove(&window, moved + QPoint(100, 30));
    assert(state.buttons == CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
    assert(state.touches[0].id == swipe_id && state.touches[0].x == 1151 && state.touches[0].y == 604);
    assert(history_event(bridge, packet_offset + 1)[0] == 0xd0);
    assert(history_event(bridge, packet_offset + 1)[1] == swipe_id);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, moved + QPoint(100, 30));
    assert(state.touches[0].id == tap_id && state.touches[1].id == -1);
    assert(sender.history_packet_len == packet_offset + 3);
    assert(history_event(bridge, packet_offset + 2)[0] == 0xc0 && history_event(bridge, packet_offset + 2)[1] == swipe_id);
    expect_tap_finished(bridge, 479);
    qInfo("PASS a swipe sends its own movement while the previous tap click is still held");

    const auto packets_before_rapid = sender.history_packet_len;
    for (const auto &position : {start, moved})
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, position);
    assert(QTest::qWaitFor([&] {
        return state.touches[0].id >= 0 && state.touches[0].x == 959 &&
            state.buttons == CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
    }, 500));
    expect_tap_finished(bridge, 959);
    int clicks_down = 0, clicks_up = 0;
    for (size_t offset = packets_before_rapid; offset < sender.history_packet_len; ++offset) {
        const auto *event = history_event(bridge, offset);
        clicks_down += event[0] == 0x80 && event[1] == 0xb1;
        clicks_up += event[0] == 0x80 && event[1] == 0x91;
    }
    assert(clicks_down == 2 && clicks_up == 2);
    qInfo("PASS rapid taps get separate click pulses at their own positions");

    QTest::touchEvent(&window, device).press(0, start).commit();
    QTouchEvent cancel(QEvent::TouchCancel, device);
    QCoreApplication::sendEvent(&window, &cancel);
    assert(cancel.isAccepted());
    expect_released(bridge);
    QTest::touchEvent(&window, device).release(0, start).commit();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, start);
    QObject grab_owner;
    window.grabInput(&grab_owner, nullptr);
    expect_released(bridge);
    assert(history_event(bridge, sender.history_packet_len - 1)[0] == 0xc0);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, start);
    window.releaseInput(&grab_owner);
    qInfo("PASS cancel and input grab clear contact in the outgoing history");

    auto closing_owner = std::make_unique<QObject>();
    window.grabInput(closing_owner.get(), nullptr);
    window.grabInput(closing_owner.get(), nullptr);
    assert(window.input_grabs.size() == 1);
    window.grabInput(&grab_owner, nullptr);
    closing_owner.reset();
    assert(window.input_grabs.size() == 1);
    QObject stale_owner;
    window.releaseInput(&stale_owner);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, start);
    expect_released(bridge);
    window.releaseInput(&grab_owner);
    assert(window.input_grabs.isEmpty());
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, start);
    expect_touch(bridge, 479);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, start);
    expect_tap_finished(bridge, 479);
    qInfo("PASS duplicate acquisitions, owner destruction and stale releases preserve the remaining grab");

    for (auto source : {Qt::MouseEventSynthesizedBySystem, Qt::MouseEventSynthesizedByQt}) {
        const auto before_synthesized = sender.history_seq_num;
        send_mouse(window, QEvent::MouseButtonPress, start, source);
        expect_touch(bridge, 479);
        assert(!bridge.long_press_timer.isActive());
        assert(sender.history_seq_num > before_synthesized);
        send_mouse(window, QEvent::MouseButtonRelease, start, source);
        expect_tap_finished(bridge, 479);
    }
    qInfo("PASS system- and Qt-synthesized mouse taps start an immediate bridge touch");

    qmlRegisterUncreatableType<StreamSession>("org.streetpea.chiaking", 1, 0, "ChiakiSession", {});
    QQmlEngine engine;
    engine.rootContext()->setContextProperty("testBridgeWindow", &window);
    engine.rootContext()->setContextProperty("testSession", &bridge);
    QQmlComponent fixture(&engine);
    fixture.setData(R"qml(
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material
import org.streetpea.chiaking
Item {
    width: 1000; height: 500
    /* CURRENT_BRIDGE_CONTROLS */
    property alias stopped: testChiaki.stopped
    property alias session: testChiaki.session
    property alias rumble: testSettings.rumbleHapticsIntensity
    QtObject {
        id: testChiaki
        property var window: testBridgeWindow
        property var session: testSession
        property bool stopped: false
        function stopSession(sleep) { stopped = !sleep }
        property QtObject settings: QtObject {
            id: testSettings
            property int audioVideoDisabled: 3
            property bool veyraAutoReconnect: false
            property int rumbleHapticsIntensity: 3
        }
    }
    StackView {
        id: stack
        anchors.fill: parent
        initialItem: Item {
            id: view
            property bool sessionError: false
            property bool sessionLoading: false
            Item { id: spinner; anchors.centerIn: parent }
            /* BRIDGE_PANE */
            /* BRIDGE_DISABLED_LABELS */
        }
    }
}
)qml", QUrl("file:///touchpad-panel-fixture.qml"));
    if (!fixture.isReady())
        qFatal("%s", qPrintable(fixture.errorString()));
    std::unique_ptr<QObject> root(fixture.createWithInitialProperties({
        {"parent", QVariant::fromValue(window.quick_window->contentItem())}
    }));
    assert(root);
    window.quick_item = qobject_cast<QQuickItem *>(root.get());
    assert(!window.quick_window->findChild<QQuickItem *>("veyraBridgeControls"));
    auto *panel = root->property("bridgeControls").value<QQuickItem *>();
    assert(panel);
    const auto blank = panel->mapToScene(QPointF(panel->property("leftPadding").toReal() / 2,
                                                panel->height() / 2)).toPoint();
    assert(panel->contains(panel->mapFromScene(blank)));
    const auto panel_items = panel->findChildren<QQuickItem *>();
    const auto reconnect_box = std::find_if(panel_items.cbegin(), panel_items.cend(), [](const QQuickItem *item) {
        return item->metaObject()->indexOfSignal("clicked()") >= 0 &&
            item->property("text").toString() == QStringLiteral("自动重连（局域网）");
    });
    assert(reconnect_box != panel_items.cend());
    const auto button = (*reconnect_box)->mapToScene((*reconnect_box)->boundingRect().center()).toPoint();

    const int before_blank_qml_events = window.quick_window->pointer_events;
    QTest::touchEvent(&window, device).press(0, blank).commit();
    expect_touch(bridge, static_cast<int>(blank.x() * bridge.PS_TOUCHPAD_MAX_X / window.width()));
    QTest::touchEvent(&window, device).release(0, blank).commit();
    expect_tap_finished(bridge, static_cast<int>(blank.x() * bridge.PS_TOUCHPAD_MAX_X / window.width()));
    assert(window.quick_window->pointer_events == before_blank_qml_events);
    qInfo("PASS a touch in the bridge pane padding creates a PS5 contact");

    const auto before_panel = sender.history_seq_num;
    const int qml_events = window.quick_window->pointer_events;
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, button);
    assert(sender.history_seq_num == before_panel);
    assert(window.quick_window->pointer_events == qml_events + 2);
    send_mouse(window, QEvent::MouseButtonPress, button, Qt::MouseEventSynthesizedBySystem);
    send_mouse(window, QEvent::MouseButtonRelease, button, Qt::MouseEventSynthesizedBySystem);
    assert(sender.history_seq_num == before_panel);
    assert(window.quick_window->pointer_events == qml_events + 4);
    qInfo("PASS native and synthesized connecting-pane button presses reach QML without creating a PS5 touch");

    QTest::mouseMove(&window, button);
    assert(window.cursor().shape() == Qt::ArrowCursor);
    QTest::mouseMove(&window, blank);
    assert(!window.has_video && window.cursor().shape() == Qt::BlankCursor);
    window.grabInput(&grab_owner, nullptr);
    assert(window.cursor().shape() == Qt::ArrowCursor);
    QTest::mouseMove(&window, start + QPoint(1, 0));
    assert(window.cursor().shape() == Qt::ArrowCursor);
    window.releaseInput(&grab_owner);
    assert(window.cursor().shape() == Qt::BlankCursor);
    window.settings_storage.hide_cursor = false;
    QTest::mouseMove(&window, start);
    assert(window.cursor().shape() == Qt::ArrowCursor);
    qInfo("PASS bridge cursor follows the button, input grabs and the hide-cursor setting without video");

    const QPoint center(window.width() / 2, window.height() / 2);
    assert(QQmlProperty::write(panel, "anchors.verticalCenterOffset", center.y() - button.y()));
    assert((*reconnect_box)->contains((*reconnect_box)->mapFromScene(center)));
    assert(QTest::qWaitForWindowActive(&window));
    QCursor::setPos(window.mapToGlobal(start));
    window.resetBridgePointerUi();
    assert(window.bridge_controls_timer.interval() == 4000);
    assert(window.bridgeControlsShown() && panel->isEnabled());
    assert(QCursor::pos() == window.mapToGlobal(center));
    assert(window.cursor().shape() == Qt::BlankCursor);
    const int before_parked_click = window.quick_window->pointer_events;
    send_mouse(window, QEvent::MouseButtonPress, center, Qt::MouseEventSynthesizedBySystem);
    expect_touch(bridge, 959);
    send_mouse(window, QEvent::MouseButtonRelease, center, Qt::MouseEventSynthesizedBySystem);
    expect_tap_finished(bridge, 959);
    assert(window.quick_window->pointer_events == before_parked_click);

    QTest::touchEvent(&window, device).press(0, center).commit();
    expect_released(bridge);
    QTest::touchEvent(&window, device).release(0, center).commit();
    assert(window.quick_window->pointer_events > before_parked_click);
    qInfo("PASS startup parks the cursor and routes a relative mouse tap to the touchpad while a direct touch can reach the visible control");

    QCursor::setPos(window.mapToGlobal(start));
    QTest::mouseMove(&window, start);
    assert(window.cursor().shape() == Qt::ArrowCursor);
    assert(QMetaObject::invokeMethod(*reconnect_box, "clicked"));
    assert(QCursor::pos() == window.mapToGlobal(center));
    assert(window.cursor().shape() == Qt::BlankCursor);
    qInfo("PASS completing a connecting-pane button click recenters the cursor");

    QTest::qWait(4100);
    assert(!window.bridgeControlsShown() && !panel->isEnabled());
    QTest::touchEvent(&window, device).press(0, center).commit();
    expect_touch(bridge, 959);
    QTest::touchEvent(&window, device).release(0, center).commit();
    expect_tap_finished(bridge, 959);
    QTest::qWait(200);
    assert(!panel->isVisible());
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, center);
    expect_touch(bridge, 959);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, center);
    expect_tap_finished(bridge, 959);
    QTest::mouseMove(&window, QPoint(500, 100));
    assert(!window.bridgeControlsShown());
    QTest::mouseMove(&window, QPoint(500, 10));
    assert(window.bridgeControlsShown() && panel->isEnabled());
    QTest::qWait(220);
    assert(panel->isVisible());
    const auto before_revealed_click = sender.history_seq_num;
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, center);
    assert(sender.history_seq_num == before_revealed_click);
    qInfo("PASS the idle pane fades without intercepting touch or mouse presses and a top-edge move restores the controls");

    QEvent activate(QEvent::WindowActivate);
    QCoreApplication::sendEvent(&window, &activate);
    QFocusEvent focus_in(QEvent::FocusIn);
    QCoreApplication::sendEvent(&window, &focus_in);
    const QPoint outside_panel(150, 250);
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, outside_panel);
    expect_touch(bridge, 287);
    QFocusEvent focus_out(QEvent::FocusOut);
    QCoreApplication::sendEvent(&window, &focus_out);
    expect_released(bridge);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, outside_panel);
    QEvent deactivate(QEvent::WindowDeactivate);
    QCoreApplication::sendEvent(&window, &deactivate);
    qInfo("PASS bridge focus loss clears a touchpad gesture");

    auto *ps = panel->findChild<QQuickItem *>("veyraBridgePs");
    auto *options = panel->findChild<QQuickItem *>("veyraBridgeOptions");
    auto *host_label = panel->findChild<QQuickItem *>("veyraBridgeHost");
    auto *input_label = panel->findChild<QQuickItem *>("veyraBridgeInput");
    auto *rumble_label = panel->findChild<QQuickItem *>("veyraBridgeRumble");
    auto *disabled_title = root->findChild<QQuickItem *>("audioVideoDisabledTitle");
    auto *disabled_text = root->findChild<QQuickItem *>("audioVideoDisabledText");
    assert(ps && options && host_label && input_label && rumble_label && disabled_title && disabled_text);
    assert(!ps->isVisible() && !options->isVisible());
    assert(!disabled_title->isVisible() && !disabled_text->isVisible());
    StreamSession regular(false);
    assert(root->setProperty("session", QVariant::fromValue(&regular)));
    assert(!panel->isVisible() && disabled_title->isVisible() && disabled_text->isVisible());
    assert(root->setProperty("session", QVariant::fromValue(&bridge)));
    // Enter the status page with the connecting pane already hidden.
    window.setBridgeControlsShown(false, "test_idle");
    xbox.state.buttons = CHIAKI_CONTROLLER_BUTTON_CROSS;
    bridge.controllers.insert(xbox.GetDeviceID(), &xbox);
    bridge.SetConnected(true);
    bridge.SendFeedbackState();
    QTest::qWait(220);
    assert(panel->isVisible() && panel->isEnabled());
    assert(!disabled_title->isVisible() && !disabled_text->isVisible());
    assert(host_label->property("text").toString().contains(bridge.bridge_host));
    assert(input_label->property("text").toString().contains(QStringLiteral("正在转发 · Test controller")));
    assert(rumble_label->property("text").toString() == QStringLiteral("普通"));
    assert(root->setProperty("rumble", 0));
    assert(rumble_label->property("text").toString() == QStringLiteral("关闭"));
    qInfo("PASS bridge status shows host, forwarding and rumble settings while ordinary sessions keep the disabled message");

    window.quick_window->resize(window.size());
    window.quick_window->dispatch_pointer_events = true;
    window.quick_window->show();
    QCoreApplication::processEvents();
    const auto button_center = [](QQuickItem *item) {
        return item->mapToScene(item->boundingRect().center()).toPoint();
    };
    window.bridge_cursor_anchor = button_center(ps);
    window.bridge_controls_timer.start();
    QTest::qWait(4100);
    assert(panel->isVisible() && panel->isEnabled());
    assert(ps->height() >= 56 && options->height() >= 56);

    const auto check_button = [&](QQuickItem *item, uint32_t mask, uint8_t down, uint8_t up, bool touch) {
        const auto position = button_center(item);
        const auto before = sender.history_seq_num;
        if (touch)
            QTest::touchEvent(&window, device).press(0, position).commit();
        else
            QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, position);
        assert(item->property("down").toBool());
        assert(sender.history_seq_num == before);
        if (touch)
            QTest::touchEvent(&window, device).release(0, position).commit();
        else
            QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, position);
        assert(!item->property("down").toBool());
        expect_released(bridge, xbox.state.buttons | mask);
        assert(sender.history_seq_num == before + 1);
        assert(history_event(bridge, sender.history_packet_len - 1)[1] == down);
        assert(QTest::qWaitFor([&] { return bridge.bridge_button_pulses == 0; }, 500));
        expect_released(bridge, xbox.state.buttons);
        assert(sender.history_seq_num == before + 2);
        assert(history_event(bridge, sender.history_packet_len - 1)[1] == up);
    };
    for (const bool touch : {false, true}) {
        check_button(ps, CHIAKI_CONTROLLER_BUTTON_PS, 0xae, 0x8e, touch);
        check_button(options, CHIAKI_CONTROLLER_BUTTON_OPTIONS, 0xac, 0x8c, touch);
    }
    qInfo("PASS mouse and touch activate PS and OPTIONS with pressed feedback and encoded down/up edges after the idle timeout");

    const auto before_stop = sender.history_seq_num;
    QTest::touchEvent(&window, device).press(0, outside_panel).commit();
    QTest::touchEvent(&window, device).release(0, outside_panel).commit();
    const auto stop = std::find_if(panel_items.cbegin(), panel_items.cend(), [](const QQuickItem *item) {
        return item->property("text").toString() == QStringLiteral("停止桥接");
    });
    assert(stop != panel_items.cend());
    const auto stop_position = button_center(*stop);
    QTest::touchEvent(&window, device).press(0, stop_position).commit();
    QTest::touchEvent(&window, device).release(0, stop_position).commit();
    assert(root->property("stopped").toBool());
    assert(sender.history_seq_num == before_stop);
    expect_released(bridge, xbox.state.buttons);
    qInfo("PASS the status page accepts Stop Bridge and leaves blank-area touches out of controller feedback");
    bridge.SetConnected(false);
    bridge.controllers.clear();
    bridge.SendFeedbackState();
    window.bridge_cursor_anchor.reset();
    window.quick_window->dispatch_pointer_events = false;
    window.quick_window->hide();

    window.quick_item = nullptr;
    root.reset();
    check_overlay_grabs(window, engine);

    window.session = &regular;
    QCursor::setPos(window.mapToGlobal(start));
    window.resetBridgePointerUi();
    window.recenterBridgeCursor(QStringLiteral("ordinary_session"));
    assert(QCursor::pos() == window.mapToGlobal(start));
    assert(!window.bridge_controls_timer.isActive());
    send_mouse(window, QEvent::MouseButtonPress, start, Qt::MouseEventSynthesizedBySystem);
    expect_released(regular);
    send_mouse(window, QEvent::MouseButtonRelease, start, Qt::MouseEventSynthesizedBySystem);
    assert(regular.legacy_mouse_events == 0);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, start);
    expect_released(regular);
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, start);
    assert(regular.long_press_timer.isActive());
    assert(regular.session.controller_state.buttons == 0);
    QTest::qWait(480);
    expect_touch(regular, 479, CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, start);
    expect_released(regular);
    assert(regular.legacy_mouse_events == 4);
    qInfo("PASS ordinary sessions retain 400 ms long press and legacy mouse forwarding");

    assert(trace.open(QIODevice::ReadOnly));
    const auto entries = trace.readAll();
    assert(entries.startsWith("earlier run\n"));
    assert(entries.contains("pointer event=MouseButtonPress pos=250,250 source=1 inside_window=1 bridge_controls=0"
                            " grab_input=0 bridge_session=1 touchpad_handled=1 route=session_handler"
                            " accepted=1 event_handled=1 input=synthesized_mouse cursor=BlankCursor"));
    assert(entries.contains("input=real_touch cursor=BlankCursor"));
    assert(entries.contains("input=native_pointer cursor=ArrowCursor"));
    assert(entries.contains("touchpad event=MouseButtonPress decision=suppressed reason=duplicate_touch_mouse"));
    assert(entries.contains("touchpad event=MouseButtonPress decision=ignored reason=synthesized_mouse"));
    assert(entries.contains(QStringLiteral("pointer event=TouchBegin pos=%1,%2 source=n/a inside_window=1 bridge_controls=0"
                            " grab_input=0 bridge_session=1 touchpad_handled=1 route=session_handler")
                            .arg(blank.x()).arg(blank.y()).toUtf8()));
    assert(entries.contains(QStringLiteral("pointer event=MouseButtonPress pos=%1,%2 source=0 inside_window=1 bridge_controls=1"
                            " grab_input=0 bridge_session=1 touchpad_handled=0 route=bridge_controls")
                            .arg(button.x()).arg(button.y()).toUtf8()));
    assert(entries.contains("touchpad_handled=0 route=input_grabbed"));
    assert(entries.contains("bridge_feedback pointer_touch_active=1 input_block=0 input_block_meaning=unblocked"
                            " input_block_applied=0 feedback_sender_active=1 contact0_id_x_y="));
    assert(entries.contains("bridge_feedback pointer_touch_active=0 input_block=1 input_block_meaning=qml_grab"));
    assert(entries.contains("TOUCHPAD=1 TOUCHPAD_edge=down submit_result=0"));
    assert(entries.contains("TOUCHPAD=0 TOUCHPAD_edge=up submit_result=0"));
    assert(entries.contains("bridge_controls state=shown reason=session_start"));
    assert(entries.contains("bridge_controls state=hidden reason=pointer_idle"));
    assert(entries.contains("bridge_controls state=shown reason=pointer_at_top"));
    assert(entries.contains("bridge_cursor action=recenter reason=session_start"));
    assert(entries.contains("bridge_cursor action=recenter reason=auto_reconnect"));
    assert(!entries.contains("reason=ordinary_session"));
    for (const auto *focus_event : {"WindowActivate", "WindowDeactivate", "FocusIn", "FocusOut"})
        assert(entries.contains(QByteArray("bridge_window event=") + focus_event + " active="));
    qInfo("PASS diagnostic file appends pointer source, routing, touchpad decisions and bridge feedback");
}

#include "touchpad.moc"
