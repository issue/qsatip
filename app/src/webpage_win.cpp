// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
// Before Qt, whose __has_attribute breaks WebView2EnvironmentOptions.h.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dcomp.h>
#include <wrl.h>

#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include "webpage.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QStandardPaths>
#include <QWindow>

using namespace Qt::StringLiterals;
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {
const wchar_t *wide(const QString &s)
{
    return reinterpret_cast<const wchar_t *>(s.utf16());
}

// Takes over a string from WebView2.
QString taken(LPWSTR s)
{
    const QString text = QString::fromWCharArray(s ? s : L"");
    CoTaskMemFree(s);
    return text;
}

bool isWebUrl(const QUrl &url)
{
    return url.scheme() == "http"_L1 || url.scheme() == "https"_L1 || url.scheme() == "about"_L1;
}

// WebView2 as a DirectComposition visual, as only that lets the picture under
// it show through. It starts up asynchronously; what is asked before waits.
class WinWebPage : public WebPage
{
public:
    explicit WinWebPage(QWindow *window) : m_window(window), m_hwnd(reinterpret_cast<HWND>(window->winId()))
    {
        const QString data = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/webview"_s;
        QDir().mkpath(data);
        auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
        options->put_AdditionalBrowserArguments(L"--autoplay-policy=no-user-gesture-required");
        QPointer<WinWebPage> self(this);
        const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
            nullptr, wide(QDir::toNativeSeparators(data)), options.Get(),
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [self](HRESULT result, ICoreWebView2Environment *environment) -> HRESULT {
                    if (self)
                        self->createController(result, environment);
                    return S_OK;
                }).Get());
        if (FAILED(hr))
            fail(u"WebView2"_s, hr);
    }

    ~WinWebPage() override
    {
        if (m_target)
            m_target->SetRoot(nullptr);
        if (m_controller)
            m_controller->Close();
        if (m_device)
            m_device->Commit();
    }

    void setStartScript(const QString &script) override { m_script = script; }

    void open(const QUrl &url) override
    {
        m_url = url;
        if (m_ready)
            navigate();
    }

    void run(const QString &script) override
    {
        if (m_ready)
            m_view->ExecuteScript(wide(script), nullptr);
    }

    void setRect(const QRectF &rect) override
    {
        m_rect = rect;
        place();
    }

    void setVisible(bool visible) override
    {
        m_visible = visible;
        place();
    }

private:
    void fail(const QString &what, HRESULT hr)
    {
        emit failed(u"%1: 0x%2"_s.arg(what, QString::number(quint32(hr), 16)));
    }

    void createController(HRESULT hr, ICoreWebView2Environment *environment)
    {
        ComPtr<ICoreWebView2Environment10> env;
        ComPtr<ICoreWebView2ControllerOptions> options;
        if (SUCCEEDED(hr))
            hr = environment->QueryInterface(IID_PPV_ARGS(&env));
        if (SUCCEEDED(hr))
            hr = env->CreateCoreWebView2ControllerOptions(&options);
        if (SUCCEEDED(hr)) {
            // Nothing the pages set is kept.
            options->put_IsInPrivateModeEnabled(TRUE);
            QPointer<WinWebPage> self(this);
            hr = env->CreateCoreWebView2CompositionControllerWithOptions(
                m_hwnd, options.Get(),
                Callback<ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler>(
                    [self](HRESULT result, ICoreWebView2CompositionController *controller) -> HRESULT {
                        if (self)
                            self->start(result, controller);
                        return S_OK;
                    }).Get());
        }
        if (FAILED(hr))
            fail(u"WebView2 environment"_s, hr);
    }

    void start(HRESULT hr, ICoreWebView2CompositionController *composition)
    {
        ComPtr<ICoreWebView2Controller3> controller;
        if (SUCCEEDED(hr))
            hr = composition->QueryInterface(IID_PPV_ARGS(&controller));
        if (SUCCEEDED(hr))
            hr = controller->get_CoreWebView2(&m_view);
        if (SUCCEEDED(hr))
            hr = DCompositionCreateDevice2(nullptr, IID_PPV_ARGS(&m_device));
        if (SUCCEEDED(hr))
            hr = m_device->CreateTargetForHwnd(m_hwnd, TRUE, &m_target);
        if (SUCCEEDED(hr))
            hr = m_device->CreateVisual(&m_visual);
        if (SUCCEEDED(hr))
            hr = composition->put_RootVisualTarget(m_visual.Get());
        if (FAILED(hr)) {
            if (controller)
                controller->Close();
            fail(u"WebView2 controller"_s, hr);
            return;
        }
        m_controller = controller;
        m_controller->put_DefaultBackgroundColor({0, 0, 0, 0});
        // The zoom fits the page to the rectangle, whatever the screen's scale.
        m_controller->put_ShouldDetectMonitorScaleChanges(FALSE);
        m_controller->put_RasterizationScale(1);
        applySettings();
        watch();
        m_view->AddScriptToExecuteOnDocumentCreated(wide(m_script), nullptr);
        QPointer<WinWebPage> self(this);
        m_view->CallDevToolsProtocolMethod(
            L"Fetch.enable", LR"({"patterns":[{"urlPattern":"*","resourceType":"Document","requestStage":"Response"}]})",
            Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>([self](HRESULT result, LPCWSTR) -> HRESULT {
                if (!self)
                    return S_OK;
                if (FAILED(result)) {
                    self->fail(u"Fetch.enable"_s, result);
                    return S_OK;
                }
                self->m_ready = true;
                self->place();
                self->navigate();
                return S_OK;
            }).Get());
    }

    void applySettings()
    {
        ComPtr<ICoreWebView2Settings> settings;
        if (FAILED(m_view->get_Settings(&settings)))
            return;
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->put_AreDefaultScriptDialogsEnabled(FALSE);
        settings->put_AreDevToolsEnabled(FALSE);
        settings->put_AreHostObjectsAllowed(FALSE);
        settings->put_IsBuiltInErrorPageEnabled(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_IsZoomControlEnabled(FALSE);
        ComPtr<ICoreWebView2Settings3> more;
        if (FAILED(settings.As(&more)))
            return;
        more->put_AreBrowserAcceleratorKeysEnabled(FALSE);
        LPWSTR agent = nullptr;
        more->get_UserAgent(&agent);
        more->put_UserAgent(wide(taken(agent) + u" HbbTV/1.5.1 (;QSatIP;;;;)"_s));
    }

    // Closing the controller in the destructor ends the callbacks.
    void watch()
    {
        EventRegistrationToken token;
        m_view->add_WebMessageReceived(
            Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                [this](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) -> HRESULT {
                    LPWSTR text = nullptr;
                    if (SUCCEEDED(args->TryGetWebMessageAsString(&text)))
                        emit message(taken(text).toUtf8());
                    return S_OK;
                }).Get(), &token);
        m_view->add_NavigationStarting(
            Callback<ICoreWebView2NavigationStartingEventHandler>(
                [](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) -> HRESULT {
                    LPWSTR uri = nullptr;
                    args->get_Uri(&uri);
                    if (!isWebUrl(QUrl(taken(uri))))
                        args->put_Cancel(TRUE);
                    return S_OK;
                }).Get(), &token);
        m_view->add_NavigationCompleted(
            Callback<ICoreWebView2NavigationCompletedEventHandler>(
                [this](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *args) -> HRESULT {
                    BOOL ok = FALSE;
                    COREWEBVIEW2_WEB_ERROR_STATUS status = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
                    args->get_IsSuccess(&ok);
                    args->get_WebErrorStatus(&status);
                    // Given up for a newer page.
                    if (!ok && status != COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED
                        && status != COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_ABORTED)
                        emit failed(u"page error %1"_s.arg(int(status)));
                    return S_OK;
                }).Get(), &token);
        m_view->add_NewWindowRequested(
            Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                [](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) -> HRESULT {
                    return args->put_Handled(TRUE);
                }).Get(), &token);
        m_view->add_ProcessFailed(
            Callback<ICoreWebView2ProcessFailedEventHandler>(
                [this](ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *args) -> HRESULT {
                    COREWEBVIEW2_PROCESS_FAILED_KIND kind = COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED;
                    args->get_ProcessFailedKind(&kind);
                    // The browser starts the others again.
                    if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED
                        || kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED)
                        emit failed(u"web process ended"_s);
                    return S_OK;
                }).Get(), &token);
        ComPtr<ICoreWebView2_4> downloads;
        if (SUCCEEDED(m_view.As(&downloads)))
            downloads->add_DownloadStarting(
                Callback<ICoreWebView2DownloadStartingEventHandler>(
                    [](ICoreWebView2 *, ICoreWebView2DownloadStartingEventArgs *args) -> HRESULT {
                        args->put_Handled(TRUE); // without its window
                        return args->put_Cancel(TRUE);
                    }).Get(), &token);
        if (SUCCEEDED(m_view->GetDevToolsProtocolEventReceiver(L"Fetch.requestPaused", &m_paused)))
            m_paused->add_DevToolsProtocolEventReceived(
                Callback<ICoreWebView2DevToolsProtocolEventReceivedEventHandler>(
                    [this](ICoreWebView2 *, ICoreWebView2DevToolsProtocolEventReceivedEventArgs *args) -> HRESULT {
                        LPWSTR json = nullptr;
                        if (SUCCEEDED(args->get_ParameterObjectAsJson(&json)))
                            goOn(QJsonDocument::fromJson(taken(json).toUtf8()).object());
                        return S_OK;
                    }).Get(), &token);
    }

    void call(const wchar_t *method, const QJsonObject &parameters,
              ICoreWebView2CallDevToolsProtocolMethodCompletedHandler *done = nullptr)
    {
        m_view->CallDevToolsProtocolMethod(
            method, wide(QString::fromUtf8(QJsonDocument(parameters).toJson(QJsonDocument::Compact))), done);
    }

    // The browser would download the TV page types, so they are handed over as
    // XHTML. A new header alone comes too late for that.
    void goOn(const QJsonObject &paused)
    {
        const QJsonObject id{{u"requestId"_s, paused.value(u"requestId"_s)}};
        QJsonArray headers;
        bool tv = false;
        for (const QJsonValue &value : paused.value(u"responseHeaders"_s).toArray()) {
            QJsonObject header = value.toObject();
            const QString name = header.value(u"name"_s).toString().toLower();
            // The body comes unpacked.
            if (name == "content-encoding"_L1 || name == "content-length"_L1 || name == "transfer-encoding"_L1)
                continue;
            if (name == "content-type"_L1) {
                const QString full = header.value(u"value"_s).toString();
                const QString type = full.section(u';', 0, 0).trimmed().toLower();
                if (type == "application/vnd.hbbtv.xhtml+xml"_L1 || type == "application/ce-html+xml"_L1) {
                    tv = true;
                    const QString rest = full.section(u';', 1);
                    header[u"value"_s] = rest.isEmpty() ? u"application/xhtml+xml"_s : u"application/xhtml+xml;"_s + rest;
                }
            }
            headers << header;
        }
        const int status = paused.value(u"responseStatusCode"_s).toInt();
        if (!tv || (status >= 300 && status < 400)) {
            call(L"Fetch.continueRequest", id);
            return;
        }
        QJsonObject answer = id;
        answer[u"responseCode"_s] = status;
        answer[u"responseHeaders"_s] = headers;
        QPointer<WinWebPage> self(this);
        call(L"Fetch.getResponseBody", id,
             Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                 [self, id, answer](HRESULT result, LPCWSTR json) -> HRESULT {
                     if (!self)
                         return S_OK;
                     if (FAILED(result)) {
                         self->call(L"Fetch.continueRequest", id);
                         return S_OK;
                     }
                     const QJsonObject got = QJsonDocument::fromJson(QString::fromWCharArray(json).toUtf8()).object();
                     const QString body = got.value(u"body"_s).toString();
                     QJsonObject full = answer;
                     full[u"body"_s] = got.value(u"base64Encoded"_s).toBool() ? body
                                                                             : QString::fromLatin1(body.toUtf8().toBase64());
                     self->call(L"Fetch.fulfillRequest", full);
                     return S_OK;
                 }).Get());
    }

    void navigate()
    {
        if (m_url.isEmpty())
            return;
        const HRESULT hr = m_view->Navigate(wide(QString::fromUtf8(m_url.toEncoded())));
        if (FAILED(hr))
            fail(u"Navigate"_s, hr);
    }

    void place()
    {
        if (!m_controller || m_rect.isEmpty())
            return;
        const double scale = m_window ? m_window->devicePixelRatio() : 1;
        const LONG width = qRound(m_rect.width() * scale), height = qRound(m_rect.height() * scale);
        m_controller->SetBoundsAndZoomFactor({0, 0, width, height}, double(width) / Width);
        m_visual->SetOffsetX(float(qRound(m_rect.x() * scale)));
        m_visual->SetOffsetY(float(qRound(m_rect.y() * scale)));
        m_controller->put_IsVisible(m_visible);
        m_target->SetRoot(m_visible ? m_visual.Get() : nullptr);
        m_device->Commit();
    }

    QPointer<QWindow> m_window;
    HWND m_hwnd;
    QUrl m_url;
    QString m_script;
    QRectF m_rect;
    bool m_visible = false;
    bool m_ready = false;
    ComPtr<ICoreWebView2Controller3> m_controller;
    ComPtr<ICoreWebView2> m_view;
    ComPtr<ICoreWebView2DevToolsProtocolEventReceiver> m_paused;
    ComPtr<IDCompositionDevice> m_device;
    ComPtr<IDCompositionTarget> m_target;
    ComPtr<IDCompositionVisual> m_visual;
};
}

bool WebPage::supported()
{
    static const bool found = [] {
        LPWSTR version = nullptr;
        return SUCCEEDED(GetAvailableCoreWebView2BrowserVersionString(nullptr, &version)) && !taken(version).isEmpty();
    }();
    return found;
}

std::unique_ptr<WebPage> WebPage::create(QWindow *window)
{
    return std::make_unique<WinWebPage>(window);
}
