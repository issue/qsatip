// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
// The TV functions that HbbTV pages expect (ETSI TS 102 796), for a normal browser.
(() => {
    if (window.__qsatip)
        return;
    const cfg = @CONFIG@;
    const send = o => {
        const text = JSON.stringify(o);
        if (window.webkit?.messageHandlers?.qsatip)
            window.webkit.messageHandlers.qsatip.postMessage(text);
        else if (window.qsatipHost)
            window.qsatipHost.postMessage(text);
        else
            window.chrome?.webview?.postMessage(text);
    };
    const log = (...a) => send({ type: 'log', text: a.join(' ') });
    let volume = cfg.volume;

    // ---- Keys ----
    const VK = { RED: 403, GREEN: 404, YELLOW: 405, BLUE: 406, LEFT: 37, UP: 38, RIGHT: 39, DOWN: 40, ENTER: 13,
                 BACK: 461, PLAY: 415, PAUSE: 19, PLAY_PAUSE: 463, STOP: 413, FAST_FWD: 417, REWIND: 412,
                 INFO: 457, GUIDE: 458, TELETEXT: 459 };
    for (let i = 0; i < 10; ++i)
        VK[i] = 48 + i;
    window.KeyEvent = window.KeyEvent || {};
    for (const k in VK) {
        window['VK_' + k] = VK[k];
        window.KeyEvent['VK_' + k] = VK[k];
    }
    // True when the page took the key.
    function press(code) {
        let used = false;
        const target = document.activeElement || document.body || document;
        for (const type of ['keydown', 'keypress', 'keyup']) {
            const e = new KeyboardEvent(type, { bubbles: true, cancelable: true });
            for (const name of ['keyCode', 'which', 'charCode'])
                Object.defineProperty(e, name, { value: name === 'charCode' && type !== 'keypress' ? 0 : code });
            const go = target.dispatchEvent(e);
            used ||= !go;
            if (type === 'keydown' && go && code === VK.ENTER && /^(a|button|input)$/i.test(target.tagName))
                target.click();
        }
        return used;
    }

    // ---- Events: addEventListener and the onXxx properties ----
    function fire(el, name, ...args) {
        setTimeout(() => {
            const h = el['on' + name];
            if (typeof h === 'function')
                h.apply(el, args);
            const e = new Event(name);
            if (name === 'PlayStateChange')
                [e.state, e.error] = args;
            el.dispatchEvent(e);
        }, 0);
    }

    // ---- Channel ----
    const channel = { channelType: 0, idType: 12, ccid: 'ccid:1', onid: cfg.onid, tsid: cfg.tsid, sid: cfg.sid,
                      nid: cfg.onid, name: cfg.name, longName: cfg.name, majorChannel: 1, terminalChannel: 1,
                      favourite: false, locked: false, manualBlock: false, ipBroadcastID: '' };
    const list = items => Object.assign([...items], { item: i => items[i] });
    const channels = Object.assign(list([channel]), {
        getChannel: () => channel, getChannelByTriplet: () => channel, getChannelBySourceID: () => null });

    // ---- Applications ----
    // dvb://current.ait/<organisation>.<application> is looked up in the channel's AIT.
    function resolve(url) {
        const m = /^dvb:\/\/current\.ait\/([0-9a-f]+)\.([0-9a-f]+)(.*)$/i.exec(url);
        if (!m)
            return new URL(url, document.baseURI).href;
        const app = cfg.apps.find(a => a.org === parseInt(m[1], 16) && a.id === parseInt(m[2], 16) && a.control !== 7);
        if (!app)
            return null;
        let more = m[3].replace(/^\//, '');
        if (more.startsWith('?') && app.url.includes('?'))
            more = '&' + more.slice(1);
        return app.url + more;
    }
    const keyset = { RED: 1, GREEN: 2, YELLOW: 4, BLUE: 8, NAVIGATION: 16, VCR: 32, SCROLL: 64, INFO: 128,
                     NUMERIC: 256, ALPHA: 512, OTHER: 1024, value: 0, otherKeys: [], maximumValue: 1023,
                     setValue(v) { this.value = v; return v; }, getKeyIcon: () => null };
    const application = {
        visible: true, active: true, isPrimaryReceiver: true, window,
        privateData: { keyset, currentChannel: channel, getFreeMem: () => 64 * 1024 * 1024 },
        show() { document.documentElement.style.visibility = ''; return true; },
        hide() { document.documentElement.style.visibility = 'hidden'; return true; },
        activate() {}, activateInput: () => true, deactivateInput() {}, deactivate() {},
        createApplication(url) {
            const target = resolve(url);
            log('createApplication', url, '->', target);
            if (target)
                location.href = target;
            return target ? application : null;
        },
        destroyApplication() {
            log('destroyApplication');
            // Back to the start page; from there, to the live picture.
            if (location.href.split(/[?#]/)[0] === cfg.start.split(/[?#]/)[0])
                send({ type: 'close' });
            else
                location.href = cfg.start;
        },
        addEventListener() {}, removeEventListener() {},
    };
    const manager = { getOwnerApplication: () => application, getChildApplications: () => list([]), gc() {},
                      widgets: [], onLowMemory: null };

    // ---- Settings and capabilities ----
    const configuration = {
        configuration: { preferredAudioLanguage: 'deu', preferredSubtitleLanguage: 'deu', preferredUILanguage: 'deu',
                         countryId: 'DEU', subtitlesEnabled: false, timeShiftSynchronized: false,
                         getText: () => null, setText() {} },
        localSystem: { deviceID: '', systemReady: true, vendorName: 'QSatIP', modelName: '', softwareVersion: '',
                       hardwareVersion: '', familyName: '', serialNumber: '', volume: 100, mute: false,
                       networkInterfaces: list([]), outputs: list([]) },
        requestAccessToDistinctiveIdentifier(cb) { setTimeout(() => cb && cb(false), 0); },
    };
    const profiles = '<profilelist xmlns="http://www.oipf.tv/profiles"><ui_profile name="OITF_HD_UIPROF+DVB_S+TRICKMODE">'
        + '<ext><parentalcontrol schemes="dvb-si">true</parentalcontrol></ext></ui_profile>'
        + '<audio_profile name="MPEG1_L3" type="audio/mpeg"/><audio_profile name="HEAAC" type="audio/mp4"/>'
        + '<video_profile name="MP4_AVC_SD_25_HEAAC" type="video/mp4"/><video_profile name="MP4_AVC_HD_25_HEAAC" type="video/mp4"/>'
        + '</profilelist>';
    const capabilities = { xmlCapabilities: new DOMParser().parseFromString(profiles, 'text/xml'),
                           extraSDVideoDecodes: 0, extraHDVideoDecodes: 0, extraUHDVideoDecodes: 0,
                           hasCapability: name => /OITF_(SD|HD)_UIPROF|TRICKMODE|DVB_S/.test(name) && !/DRM/.test(name) };

    // ---- Live picture ----
    const broadcast = {
        currentChannel: channel, playState: 2, programmes: list([]), fullScreen: false, COMPONENT_TYPE_VIDEO: 0,
        COMPONENT_TYPE_AUDIO: 1, COMPONENT_TYPE_SUBTITLE: 2,
        bindToCurrentChannel() {
            this.__state = 2;
            fire(this, 'PlayStateChange', 2);
            return channel;
        },
        setChannel(c) { this.__state = 2; fire(this, 'ChannelChangeSucceeded', c); fire(this, 'PlayStateChange', 2); },
        prevChannel() {}, nextChannel() {},
        stop() { this.__state = 3; fire(this, 'PlayStateChange', 3); },
        release() { this.__state = 0; fire(this, 'PlayStateChange', 0); },
        getChannelConfig: () => ({ channelList: channels, favouriteLists: list([]), currentChannel: channel }),
        createChannelObject: () => channel, createChannelList: () => channels,
        setFullScreen(on) { fire(this, 'FullScreenChange', on); }, setVolume: () => true, getVolume: () => 100,
        getComponents: () => list([]), getCurrentActiveComponents: () => list([]), selectComponent() {},
        unselectComponent() {}, addStreamEventListener() {}, removeStreamEventListener() {},
    };

    // ---- Videos of the media libraries ----
    // A <video> in the object's place.
    function setState(el, state, error) {
        el.__state = state;
        fire(el, 'PlayStateChange', state, error);
    }
    function unload(el) {
        el.__loaded = null;
        el.__dash?.destroy();
        el.__dash = null;
        el.__video?.remove();
        el.__video = null;
    }
    // dash.js is only loaded when a page needs it.
    const waiting = new Set();
    function playDash(el) {
        if (!window.dashjs) {
            if (!waiting.size)
                send({ type: 'dash' });
            waiting.add(el);
            return;
        }
        const dash = el.__dash = window.dashjs.MediaPlayer().create();
        // Else it asks a time server of its own.
        dash.clearDefaultUTCTimingSources();
        dash.updateSettings({ streaming: { text: { defaultEnabled: false } } });
        dash.on('error', e => {
            log('dash error', e.error?.code, e.error?.message);
            if (el.__dash === dash && !el.__video.readyState)
                setState(el, 6, 0);
        });
        dash.initialize(el.__video, el.__loaded, !el.__paused);
    }
    function player(el) {
        if (el.__video)
            return el.__video;
        const v = document.createElementNS('http://www.w3.org/1999/xhtml', 'video');
        el.__video = v;
        v.volume = volume;
        const place = () => {
            if (el.__video !== v)
                return;
            if (!el.isConnected)
                return v.pause(), unload(el);
            const r = el.getBoundingClientRect();
            v.style.cssText = `position:fixed;left:${r.left}px;top:${r.top}px;width:${r.width}px;height:${r.height}px;`
                + 'background:#000;pointer-events:none;';
            requestAnimationFrame(place);
        };
        el.parentNode.insertBefore(v, el.nextSibling);
        place();
        v.onplaying = () => setState(el, v.playbackRate ? 1 : 2);
        v.onwaiting = () => setState(el, 4);
        v.onpause = () => { if (!v.ended && el.__state !== 0) setState(el, 2); };
        v.onended = () => setState(el, 5);
        v.onerror = () => { log('video error', v.error && v.error.message); setState(el, 6, 0); };
        v.ontimeupdate = () => fire(el, 'PlayPositionChanged', v.currentTime * 1000);
        return v;
    }
    const av = {
        play(speed) {
            const url = this.__data || this.getAttribute('data');
            if (!url)
                return false;
            const v = player(this);
            this.__paused = speed === 0;
            if (speed === 0)
                return v.pause(), true;
            if (this.__loaded !== url) {
                this.__loaded = url;
                log('play', this.type, url);
                setState(this, 3);
                if (/dash\+xml/.test(this.type) || /\.mpd([?#]|$)/.test(url)) {
                    playDash(this);
                    return true;
                }
                v.src = url;
            }
            if (waiting.has(this))
                return true;
            v.playbackRate = Math.min(Math.max(speed || 1, 0.25), 8);
            v.play().catch(e => log('play failed', e.message));
            return true;
        },
        stop() {
            this.__video?.removeAttribute('src');
            unload(this);
            setState(this, 0);
            return true;
        },
        seek(ms) { if (this.__video) this.__video.currentTime = ms / 1000; return true; },
        setVolume: () => true, getVolume: () => 100, next: () => false, previous: () => false,
        setFullScreen() {}, focus() {}, queue: () => false, getComponents: () => list([]),
        getCurrentActiveComponents: () => list([]), selectComponent() {}, unselectComponent() {},
        sendDRMMessage() { return ''; }, setSource() {},
        COMPONENT_TYPE_VIDEO: 0, COMPONENT_TYPE_AUDIO: 1, COMPONENT_TYPE_SUBTITLE: 2,
    };
    const avNumbers = { playPosition: v => v.currentTime * 1000, playTime: v => (v.duration || 0) * 1000,
                        speed: v => v.paused ? 0 : v.playbackRate };

    const other = { search: { createSearch: () => null }, drm: { sendDRMMessage: () => '' } };

    function kindOf(el) {
        const type = (el.getAttribute('type') || '').toLowerCase();
        if (type === 'application/oipfapplicationmanager') return manager;
        if (type === 'application/oipfconfiguration') return configuration;
        if (type === 'application/oipfcapabilities') return capabilities;
        if (type === 'video/broadcast') return broadcast;
        if (/^(video|audio)\/|dash\+xml|mpegurl/.test(type)) return av;
        if (type === 'application/oipfdrmagent') return other.drm;
        return null;
    }

    // Everything hangs on the prototype, so it works for objects made later too.
    const proto = HTMLObjectElement.prototype;
    const names = new Set(['data', 'playState', 'error', ...Object.keys(avNumbers)]);
    for (const o of [manager, configuration, capabilities, broadcast, av, other.drm])
        Object.keys(o).forEach(n => names.add(n));
    names.delete('focus');
    for (const name of names) {
        const native = Object.getOwnPropertyDescriptor(proto, name);
        Object.defineProperty(proto, name, {
            configurable: true, enumerable: true,
            get() {
                const kind = kindOf(this);
                if (!kind && native)
                    return native.get.call(this);
                if (this.__own && name in this.__own)
                    return this.__own[name];
                if (name === 'playState' && kind)
                    return this.__state ?? (kind === broadcast ? 2 : 0);
                if (kind === av) {
                    if (name === 'data')
                        return this.__data ?? this.getAttribute('data') ?? '';
                    if (name in avNumbers)
                        return this.__video ? avNumbers[name](this.__video) : 0;
                }
                return kind ? kind[name] : undefined;
            },
            set(value) {
                // The browser would load a video by itself, so it stays here.
                if (name === 'data') {
                    if (this.__loaded && this.__loaded !== value)
                        av.stop.call(this);
                    this.__data = value;
                    if (!kindOf(this) && this.getAttribute('type'))
                        native.set.call(this, value);
                    return;
                }
                (this.__own ??= {})[name] = value;
            },
        });
    }
    const setAttribute = proto.setAttribute;
    proto.setAttribute = function (name, value) {
        if (name === 'data' && (kindOf(this) || !this.getAttribute('type')))
            this.data = value;
        else
            setAttribute.call(this, name, value);
    };

    const make = type => () => {
        const o = document.createElementNS('http://www.w3.org/1999/xhtml', 'object');
        o.setAttribute('type', type);
        return o;
    };
    window.oipfObjectFactory = {
        isObjectSupported: type => /oipf(applicationmanager|configuration|capabilities)|video\/(broadcast|mp4)/i.test(type),
        createVideoBroadcastObject: make('video/broadcast'), createVideoMpegObject: make('video/mp4'),
        createApplicationManagerObject: make('application/oipfApplicationManager'),
        createConfigurationObject: make('application/oipfConfiguration'),
        createCapabilitiesObject: make('application/oipfCapabilities'),
    };

    // ---- The live picture lies under the page ----
    const style = document.createElementNS('http://www.w3.org/1999/xhtml', 'style');
    style.textContent = 'html{overflow:hidden}object{opacity:0 !important;pointer-events:none}'
        + '.__qsatip_hole{background:transparent !important}';
    let sent = '';
    function report() {
        const objects = [...document.getElementsByTagName('object')];
        const playing = objects.some(o => o.__video && o.__video.isConnected && o.__state !== 0 && o.__state !== 5 && o.__state !== 6);
        const live = objects.filter(o => kindOf(o) === broadcast);
        let rect = [0, 0, 1, 1];
        for (const o of document.querySelectorAll('.__qsatip_hole'))
            o.classList.remove('__qsatip_hole');
        if (playing) {
            rect = [0, 0, 0, 0];
        } else if (live.length) {
            const o = live.find(e => e.__state !== 0 && e.__state !== 3 && e.getClientRects().length
                                     && getComputedStyle(e).visibility !== 'hidden');
            const r = o ? o.getBoundingClientRect() : { left: 0, top: 0, width: 0, height: 0 };
            rect = [r.left / innerWidth, r.top / innerHeight, r.width / innerWidth, r.height / innerHeight];
            // A TV shows the picture through what is behind the object.
            for (let p = o && o.parentElement; p; p = p.parentElement)
                p.classList.add('__qsatip_hole');
        }
        const text = JSON.stringify({ type: 'picture', rect, playing });
        if (text !== sent)
            send(JSON.parse(sent = text));
    }

    Object.defineProperty(window, '__qsatip', { value: {
        press,
        dashReady() {
            const objects = [...waiting];
            waiting.clear();
            objects.filter(o => o.__loaded && o.__video).forEach(playDash);
        },
        setVolume(v) {
            volume = v;
            for (const o of document.getElementsByTagName('object')) {
                if (o.__video)
                    o.__video.volume = v;
            }
        },
    } });
    window.addEventListener('error', e => log('error', e.message, (e.filename || '').split('/').pop() + ':' + e.lineno));
    const ready = () => {
        (document.head || document.documentElement).appendChild(style);
        report();
        setInterval(report, 200);
    };
    if (document.readyState === 'loading')
        document.addEventListener('DOMContentLoaded', ready);
    else
        ready();
    window.addEventListener('load', () => { if (window === top) send({ type: 'loaded' }); });
    log('page', location.href);
})();
