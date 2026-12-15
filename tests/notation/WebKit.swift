// SPDX-License-Identifier: GPL-3.0-or-later
// Run the exact offline resources on system WebKit with JUCE's URL scheme.
// This smoke test exercises the independent document path, without Tracktion.
import AppKit
import WebKit

final class TestHost: NSObject, WKURLSchemeHandler, WKNavigationDelegate {
    let directory = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
    func webView(_ webView: WKWebView, start task: WKURLSchemeTask) {
        let url = task.request.url!
        let file = url.path == "/" ? "index.html" : url.lastPathComponent
        guard ["index.html","engine.js","editor.js","interaction.js","score.js","style.css","BravuraText.otf"].contains(file),
              let data = try? Data(contentsOf: directory.appendingPathComponent(file)) else {
            task.didFailWithError(URLError(.fileDoesNotExist))
            return
        }
        let type = file.hasSuffix(".js") ? "text/javascript" : file.hasSuffix(".css") ? "text/css" : file.hasSuffix(".otf") ? "font/otf" : "text/html"
        task.didReceive(HTTPURLResponse(url: url, statusCode: 200, httpVersion: "HTTP/1.1",
            headerFields: ["Content-Type":type,"Content-Length":String(data.count)])!)
        task.didReceive(data)
        task.didFinish()
    }
    func webView(_ webView: WKWebView, stop task: WKURLSchemeTask) {}
    func webViewWebContentProcessDidTerminate(_ webView: WKWebView) {
        print("WebKit content process terminated")
        exit(5)
    }
    func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
        webView.callAsyncJavaScript("""
            if (typeof serial==='undefined') throw Error(document.body.innerText);
            await serial;
            if (!engine || !pages.length) throw Error(document.getElementById('status').textContent);
            const original=await engine.saveXml(), s=segments[0];
            await point(0,s.x+16,s.y+25,false);
            document.getElementById('up').click();
            await serial;
            const updated=await engine.saveXml();
            if(original===updated || !updated.includes('<alter>1</alter>')) throw Error('No pitch edit');
            await Promise.all([...document.images].map(i=>i.decode()));
            return document.body.innerText;
        """, arguments: [:], in: nil, in: .page) { result in
            switch result {
            case .success(let message): print("PASS offline MusicXML, SVG and pitch edit",message)
            case .failure(let error): print("WebKit test failed",error); exit(1)
            }
            webView.takeSnapshot(with: nil) { image, error in
                guard let data = image?.tiffRepresentation, let bitmap = NSBitmapImageRep(data: data),
                      let png = bitmap.representation(using: .png, properties: [:]) else { exit(2) }
                do { try png.write(to: URL(fileURLWithPath: "webkit.png")); exit(0) }
                catch { print(error); exit(3) }
            }
        }
    }
}
let application = NSApplication.shared
application.setActivationPolicy(.accessory)
let host = TestHost()
let config = WKWebViewConfiguration()
config.setURLSchemeHandler(host, forURLScheme: "juce")
let frame = NSRect(x: 0, y: 0, width: 1260, height: 860)
let window = NSWindow(contentRect: frame, styleMask: [.titled], backing: .buffered, defer: false)
let view = WKWebView(frame: frame, configuration: config)
view.navigationDelegate = host
window.contentView = view
window.orderFrontRegardless()
view.load(URLRequest(url: URL(string: "juce://juce.backend/")!))
DispatchQueue.main.asyncAfter(deadline: .now()+210) {
    print("WebKit timeout")
    view.evaluateJavaScript("document.getElementById('status').textContent") { status, _ in
        print(status ?? "Score status unavailable")
        exit(4)
    }
    DispatchQueue.main.asyncAfter(deadline: .now()+2) { exit(4) }
}
application.run()
