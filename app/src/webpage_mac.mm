// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "webpage.h"

#include <QWindow>

#import <WebKit/WebKit.h>

namespace {
bool isTvType(NSString *type)
{
    return [type isEqualToString:@"application/vnd.hbbtv.xhtml+xml"] || [type isEqualToString:@"application/ce-html+xml"];
}
bool isWebUrl(NSURL *url)
{
    NSString *scheme = url.scheme.lowercaseString;
    return [scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"] || [scheme isEqualToString:@"about"];
}
}

// The mouse and the keys stay with the app.
@interface QsatipWebView : WKWebView
@end
@implementation QsatipWebView
- (NSView *)hitTest:(NSPoint)point { return nil; }
- (BOOL)acceptsFirstResponder { return NO; }
@end

@interface QsatipWebDelegate : NSObject <WKNavigationDelegate, WKScriptMessageHandler, WKDownloadDelegate>
@property(nonatomic) WebPage *page; // null once it is gone
@property(nonatomic, weak) WKWebView *view;
@property(nonatomic, strong) WKDownload *download;
@property(nonatomic, strong) NSURL *file;
@property(nonatomic, strong) NSURL *address;
@end

@implementation QsatipWebDelegate

- (void)userContentController:(WKUserContentController *)controller didReceiveScriptMessage:(WKScriptMessage *)message
{
    if (self.page && message.frameInfo.isMainFrame && [message.body isKindOfClass:NSString.class])
        emit self.page->message(QString::fromNSString(message.body).toUtf8());
}

- (void)webView:(WKWebView *)view decidePolicyForNavigationAction:(WKNavigationAction *)action
    decisionHandler:(void (^)(WKNavigationActionPolicy))decide
{
    decide(isWebUrl(action.request.URL) ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}

// WebKit doesn't show the TV page types: take the text and load it as XHTML.
- (void)webView:(WKWebView *)view decidePolicyForNavigationResponse:(WKNavigationResponse *)response
    decisionHandler:(void (^)(WKNavigationResponsePolicy))decide
{
    if (response.canShowMIMEType)
        decide(WKNavigationResponsePolicyAllow);
    else if (response.forMainFrame && isTvType(response.response.MIMEType.lowercaseString))
        decide(WKNavigationResponsePolicyDownload);
    else
        decide(WKNavigationResponsePolicyCancel);
}

- (void)webView:(WKWebView *)view navigationResponse:(WKNavigationResponse *)response didBecomeDownload:(WKDownload *)download
{
    [self dropDownload];
    self.download = download;
    self.address = response.response.URL;
    download.delegate = self;
}

- (void)dropDownload
{
    self.download.delegate = nil;
    [self.download cancel:nil];
    self.download = nil;
    if (self.file)
        [NSFileManager.defaultManager removeItemAtURL:self.file error:nil];
    self.file = nil;
}

- (void)download:(WKDownload *)download decideDestinationUsingResponse:(NSURLResponse *)response
    suggestedFilename:(NSString *)name completionHandler:(void (^)(NSURL *))done
{
    self.file = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString]];
    done(self.file);
}

- (void)downloadDidFinish:(WKDownload *)download
{
    NSData *data = [NSData dataWithContentsOfURL:self.file];
    NSURL *address = self.address;
    [self dropDownload];
    if (data)
        [self.view loadData:data MIMEType:@"application/xhtml+xml" characterEncodingName:@"utf-8" baseURL:address];
}

- (void)download:(WKDownload *)download didFailWithError:(NSError *)error resumeData:(NSData *)data
{
    [self dropDownload];
    [self fail:error];
}

- (void)webView:(WKWebView *)view didFailProvisionalNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
    // Given up for a newer page, or turned into a download.
    if ((error.code == NSURLErrorCancelled && [error.domain isEqualToString:NSURLErrorDomain])
        || (error.code == 102 && [error.domain isEqualToString:@"WebKitErrorDomain"]))
        return;
    [self fail:error];
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView *)view
{
    if (self.page)
        emit self.page->failed(QStringLiteral("web process ended"));
}

- (void)fail:(NSError *)error
{
    if (self.page)
        emit self.page->failed(QString::fromNSString(error.localizedDescription));
}
@end

namespace {
class MacWebPage : public WebPage
{
public:
    explicit MacWebPage(QWindow *window)
    {
        WKWebViewConfiguration *config = [WKWebViewConfiguration new];
        // Nothing is kept on disk; what the pages set lasts until the app quits.
        static WKWebsiteDataStore *store = [WKWebsiteDataStore nonPersistentDataStore];
        config.websiteDataStore = store;
        config.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;
        config.upgradeKnownHostsToHTTPS = NO;
        config.applicationNameForUserAgent = @"Safari/605.1.15 HbbTV/1.5.1 (;QSatIP;;;;)";
        m_delegate = [QsatipWebDelegate new];
        m_delegate.page = this;
        [config.userContentController addScriptMessageHandler:m_delegate name:@"qsatip"];
        m_view = [[QsatipWebView alloc] initWithFrame:NSZeroRect configuration:config];
        m_view.navigationDelegate = m_delegate;
        m_delegate.view = m_view;
        // No public way to a see-through page on macOS.
        [m_view setValue:@NO forKey:@"drawsBackground"];
        m_view.hidden = YES;
        [(__bridge NSView *)reinterpret_cast<void *>(window->winId()) addSubview:m_view];
    }

    ~MacWebPage() override
    {
        m_delegate.page = nullptr;
        [m_delegate dropDownload];
        [m_view.configuration.userContentController removeAllScriptMessageHandlers];
        m_view.navigationDelegate = nil;
        [m_view stopLoading];
        [m_view removeFromSuperview];
    }

    void setStartScript(const QString &script) override
    {
        WKUserContentController *controller = m_view.configuration.userContentController;
        [controller removeAllUserScripts];
        [controller addUserScript:[[WKUserScript alloc] initWithSource:script.toNSString()
                                                        injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                                     forMainFrameOnly:NO]];
    }

    void open(const QUrl &url) override { [m_view loadRequest:[NSURLRequest requestWithURL:url.toNSURL()]]; }
    void run(const QString &script) override { [m_view evaluateJavaScript:script.toNSString() completionHandler:nil]; }

    void setRect(const QRectF &rect) override
    {
        m_view.frame = rect.toCGRect();
        m_view.pageZoom = rect.width() / Width;
    }

    void setVisible(bool visible) override { m_view.hidden = !visible; }

private:
    QsatipWebView *m_view;
    QsatipWebDelegate *m_delegate;
};
}

bool WebPage::supported()
{
    return true;
}

std::unique_ptr<WebPage> WebPage::create(QWindow *window)
{
    return std::make_unique<MacWebPage>(window);
}
