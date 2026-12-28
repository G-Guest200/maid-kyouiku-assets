#pragma once

// Android touchscreen UI optimization script injected right after AfterInit.tjs.
// Keeps shipped XP3 archives untouched while improving touch ergonomics across
// message box, title, dialog, option sliders, save/load, and backlog screens.
// Note: Uses a TJS2 class instance (not a Dictionary) and explicit global.*
// qualifiers because TJS2 Dictionary context masks global lookups.
static constexpr const char *kMaidKyouikuTouchUiTjs = R"TOUCHUI(
if (typeof global.__TouchUiInstalled == "undefined" || !global.__TouchUiInstalled) {
    global.__TouchUiInstalled = 1;

    // 1. Enable immediate tap-and-drag on every SliderLayer in the game.
    if (typeof global.SliderLayer == "Object") {
        global.SliderLayer.DefaultJumpMode = 1;
    }

    class __TouchUiMgr {
        function __TouchUiMgr() { }

        function min(a, b) { return a < b ? a : b; }
        function max(a, b) { return a > b ? a : b; }
        function clamp(v, lo, hi) { return v < lo ? lo : (v > hi ? hi : v); }

        // 2. Per-instance widget hardening: solid touch hitbox, jump-drag slider,
        //    and clear stuck PC hover state on touch release.
        function hardenWidget(obj) {
            if (obj === void || obj === null || typeof obj != "Object" || !isvalid obj) {
                return;
            }
            try {
                if (typeof global.SliderLayer == "Object" && obj instanceof "SliderLayer") {
                    obj.jumpMode = 1;
                    if (obj.hitThreshold > 0 && obj.hitThreshold < 256) {
                        obj.hitThreshold = 0;
                    }
                    return;
                }
                if (typeof global.ButtonLayer == "Object" && obj instanceof "ButtonLayer") {
                    if (typeof obj.__touchMuOrig == "undefined" && typeof obj.onMouseUp == "Object") {
                        obj.__touchMuOrig = obj.onMouseUp;
                        obj.onMouseUp = function() {
                            var r = __touchMuOrig(*);
                            if (isvalid this && Butt_mouseOn) {
                                Butt_mouseOn = 0;
                                update();
                            }
                            return r;
                        } incontextof obj;
                    }
                    if (typeof global.LinkButtonLayerBase == "Object" && obj instanceof "LinkButtonLayerBase") {
                        if (typeof obj.__touchScOrig == "undefined" && typeof obj.onStateChanged == "Object") {
                            obj.__touchScOrig = obj.onStateChanged;
                            obj.onStateChanged = function() {
                                var r = __touchScOrig(*);
                                if (isvalid this && !_inStateChange && getEnabled() && !_eventTransparent && _hitThreshold < 256) {
                                    _setHitThreshold(0);
                                }
                                return r;
                            } incontextof obj;
                        }
                        if (!obj._inStateChange && obj.getEnabled() && !obj._eventTransparent && obj._hitThreshold < 256) {
                            obj._setHitThreshold(0);
                        }
                    } else {
                        if (obj.enabled && obj.hitThreshold > 0 && obj.hitThreshold < 256) {
                            obj.hitThreshold = 0;
                        }
                    }
                }
            } catch (e) {
                global.Debug.message("[TouchUI] harden error: " + e.message);
            }
        }

        // 3. Multi-state ButtonLayer scaling preserving all normal/over/on/disable/toggle frames.
        function scaleButton(btn, newW, newH) {
            if (btn === void || btn === null || typeof btn != "Object" || !isvalid btn) {
                return 0;
            }
            if (typeof global.ButtonLayer != "Object" || !(btn instanceof "ButtonLayer")) {
                return 0;
            }
            if (!btn.Butt_imageLoaded || typeof btn.__touchScaled != "undefined") {
                return 0;
            }
            var oldW = btn.width;
            var oldH = btn.height;
            if (oldW <= 0 || oldH <= 0 || newW <= 0 || newH <= 0 || (newW == oldW && newH == oldH)) {
                return 0;
            }
            var nStates = btn.getImageButtonIndex(-1);
            if (nStates <= 0 || btn.imageWidth < oldW * nStates || btn.imageHeight < oldH) {
                return 0;
            }
            var nRows = (btn.imageHeight % oldH == 0) ? (btn.imageHeight \ oldH) : 1;
            var filterType = (typeof global.stFastLinear != "undefined") ? global.stFastLinear : 1;
            var tmp = void;
            try {
                tmp = new global.Layer(btn.window, btn.parent);
                tmp.visible = 0;
                tmp.type = btn.type;
                tmp.hasImage = 1;
                tmp.assignImages(btn);

                (global.Layer.setSize incontextof btn)(newW, newH);
                (global.Layer.setImageSize incontextof btn)(newW * nStates, newH * nRows);
                btn.face = global.dfAuto;
                btn.fillRect(0, 0, newW * nStates, newH * nRows, 0);

                for (var r = 0; r < nRows; ++r) {
                    for (var s = 0; s < nStates; ++s) {
                        btn.stretchCopy(
                            s * newW, r * newH, newW, newH,
                            tmp, s * oldW, r * oldH, oldW, oldH,
                            filterType
                        );
                    }
                }
                if (btn.Butt_hotSpotX !== void) {
                    btn.Butt_hotSpotX = int(btn.Butt_hotSpotX * newW / oldW);
                }
                if (btn.Butt_hotSpotY !== void) {
                    btn.Butt_hotSpotY = int(btn.Butt_hotSpotY * newH / oldH);
                }
                if (btn.hitType == global.htProvince) {
                    btn.hitType = global.htMask;
                }
                if (typeof global.LinkButtonLayerBase == "Object" && btn instanceof "LinkButtonLayerBase") {
                    if (!btn._inStateChange && btn.getEnabled() && !btn._eventTransparent && btn._hitThreshold < 256) {
                        btn._setHitThreshold(0);
                    }
                } else if (btn.enabled && btn.hitThreshold < 256) {
                    btn.hitThreshold = 0;
                }
                btn.__touchScaled = 1;
                btn.update();
                invalidate tmp;
                return 1;
            } catch (e) {
                if (tmp !== void && isvalid tmp) {
                    invalidate tmp;
                }
                global.Debug.message("[TouchUI] scale error on " + string(btn.name) + ": " + e.message);
                return 0;
            }
        }

        function getStorageTag(elm) {
            if (elm === void || typeof elm != "Object") {
                return "";
            }
            var s = elm.storage;
            if (typeof s == "Object" && s instanceof "Array" && s.count > 0) {
                s = s[0];
            }
            if (typeof s != "String") {
                return "";
            }
            return s.toLowerCase();
        }

        function collectWidgets(target) {
            var list = [];
            var dicts = [];
            if (typeof target.buttons == "Object" && target.buttons !== null) {
                dicts.add(target.buttons);
            }
            if (typeof target.names == "Object" && target.names !== null) {
                dicts.add(target.names);
            }
            for (var d = 0; d < dicts.count; ++d) {
                var pairs = [];
                pairs.assign(dicts[d]);
                for (var i = 0; i < pairs.count; i += 2) {
                    var obj = pairs[i + 1];
                    if (obj !== void && obj !== null && typeof obj == "Object" && isvalid obj) {
                        if (list.find(obj) < 0) {
                            list.add(obj);
                        }
                    }
                }
            }
            return list;
        }

        // 4. Message box optimization:
        //    Measured Maid Kyouiku layout (1920x304):
        //      - 6 right quick buttons originally 126x27 stacked in 1 narrow column [1781,99..1907,277]
        //      - 9 bottom icons originally ~38x54 packed into [1419,255..1761,309]
        //    Rearrange into a clean right-aligned 2x3 quick grid (top band) + enlarged 9-icon bar (bottom band).
        function optimizeMessage(target) {
            if (typeof target.buttons != "Object" || target.buttons === null) {
                return;
            }
            var btns = target.buttons;
            var tw = target.width;
            var th = target.height;
            if (tw <= 0 || th <= 0) {
                return;
            }

            var iconNames = ["option", "auto", "skip", "log", "prev", "next", "qvsave", "vreplay", "hide"];
            var quickNames = ["save", "load", "qsave", "qload", "title", "exit"];

            var icons = [];
            var quicks = [];
            for (var i = 0; i < iconNames.count; ++i) {
                var b = btns[iconNames[i]];
                if (b !== void && isvalid b && b instanceof "ButtonLayer") {
                    icons.add(b);
                }
            }
            for (var i = 0; i < quickNames.count; ++i) {
                var b = btns[quickNames[i]];
                if (b !== void && isvalid b && b instanceof "ButtonLayer") {
                    quicks.add(b);
                }
            }

            var iMinX = 99999, iMaxX = -99999, iMinY = 99999, iMaxY = -99999;
            var iSumW = 0, iMaxH = 0;
            for (var i = 0; i < icons.count; ++i) {
                var b = icons[i];
                iMinX = min(iMinX, b.left);
                iMaxX = max(iMaxX, b.left + b.width);
                iMinY = min(iMinY, b.top);
                iMaxY = max(iMaxY, b.top + b.height);
                iSumW += b.width;
                iMaxH = max(iMaxH, b.height);
            }

            var qMinX = 99999, qMaxX = -99999, qMinY = 99999, qMaxY = -99999;
            var qMaxW = 0, qMaxH = 0;
            for (var i = 0; i < quicks.count; ++i) {
                var b = quicks[i];
                qMinX = min(qMinX, b.left);
                qMaxX = max(qMaxX, b.left + b.width);
                qMinY = min(qMinY, b.top);
                qMaxY = max(qMaxY, b.top + b.height);
                qMaxW = max(qMaxW, b.width);
                qMaxH = max(qMaxH, b.height);
            }

            var mR = (typeof target.marginR != "undefined") ? target.marginR : -1;
            global.Debug.message(
                "[TouchUI] message before: target=" + tw + "x" + th + " marginR=" + mR +
                " icons(" + icons.count + ")=[" + iMinX + "," + iMinY + ".." + iMaxX + "," + iMaxY + "] maxH=" + iMaxH +
                " quicks(" + quicks.count + ")=[" + qMinX + "," + qMinY + ".." + qMaxX + "," + qMaxY + "] cell=" + qMaxW + "x" + qMaxH
            );

            // Step A: Enlarge & space the 9 bottom icons along the bottom-right strip.
            var iconTop = th;
            var rightEdge = min(tw - 14, max(qMaxX, iMaxX) + 8);
            if (icons.count > 0 && iSumW > 0 && iMaxH > 0) {
                var gap = 12;
                var iScale = 1.38;
                // Keep icon height <= 72px so they sit neatly along the bottom bar without intruding on text.
                var maxScaleH = 72.0 / iMaxH;
                var availSpan = rightEdge - max(tw \ 2 + 120, iMinX - 240);
                var maxScaleW = (availSpan - (icons.count - 1) * gap) / iSumW;
                iScale = min(iScale, min(maxScaleH, maxScaleW));
                if (iScale < 1.0) {
                    iScale = 1.0;
                }

                var scaledSumW = 0;
                var maxNewH = 0;
                for (var i = 0; i < icons.count; ++i) {
                    var b = icons[i];
                    var nw = int(b.width * iScale + 0.5);
                    var nh = int(b.height * iScale + 0.5);
                    scaleButton(b, nw, nh);
                    scaledSumW += b.width;
                    maxNewH = max(maxNewH, b.height);
                }

                var totalRowW = scaledSumW + (icons.count - 1) * gap;
                var startX = clamp(rightEdge - totalRowW, 12, tw - totalRowW - 12);
                iconTop = clamp(th - maxNewH - 2, 4, th - maxNewH);
                var curX = startX;
                for (var i = 0; i < icons.count; ++i) {
                    var b = icons[i];
                    var py = clamp(iconTop + (maxNewH - b.height) \ 2, 4, th - b.height);
                    b.setPos(clamp(curX, 4, tw - b.width - 4), py);
                    curX += b.width + gap;
                }
                global.Debug.message("[TouchUI] message icons after: scale=" + iScale + " rect=[" + startX + "," + iconTop + ".." + (curX - gap) + "," + (iconTop + maxNewH) + "]");
            }

            // Step B: Arrange the 6 quick buttons in a spacious 2x3 touch grid directly above the icon strip.
            if (quicks.count == 6 && qMaxW > 0 && qMaxH > 0) {
                var cols = 2;
                var rows = 3;
                var gapX = 10;
                var gapY = 10;
                var topBound = max(56, qMinY - 22);
                var botBound = (icons.count > 0) ? min(th - 8, iconTop - 10) : (th - 8);
                var availH = botBound - topBound;
                // Keep 2x3 grid compact enough on the right not to crowd Vietnamese dialogue lines.
                var maxGridW = min(370, tw \ 4);

                var qScale = 1.38;
                var maxScaleW = (maxGridW - (cols - 1) * gapX) / (cols * qMaxW);
                var maxScaleH = (availH - (rows - 1) * gapY) / (rows * qMaxH);
                qScale = min(qScale, min(maxScaleW, maxScaleH));
                if (qScale < 1.0) {
                    qScale = 1.0;
                }

                var cellW = int(qMaxW * qScale + 0.5);
                var cellH = int(qMaxH * qScale + 0.5);
                var totalW = cols * cellW + (cols - 1) * gapX;
                var totalH = rows * cellH + (rows - 1) * gapY;

                var gridLeft = clamp(rightEdge - totalW, 12, tw - totalW - 12);
                var gridTop = clamp(botBound - totalH, 4, th - totalH - 4);

                for (var i = 0; i < quicks.count; ++i) {
                    var b = quicks[i];
                    var nw = int(b.width * qScale + 0.5);
                    var nh = int(b.height * qScale + 0.5);
                    scaleButton(b, nw, nh);
                    var col = i % cols;
                    var row = i \ cols;
                    var px = gridLeft + col * (cellW + gapX) + (cellW - b.width) \ 2;
                    var py = gridTop + row * (cellH + gapY) + (cellH - b.height) \ 2;
                    b.setPos(clamp(px, 4, tw - b.width - 4), clamp(py, 4, th - b.height - 4));
                }
                global.Debug.message("[TouchUI] message quicks after: scale=" + qScale + " grid=(" + gridLeft + "," + gridTop + "," + totalW + "x" + totalH + ") cell=" + cellW + "x" + cellH);
            }
        }

        // 5. Collision-safe center scaling for a group of named buttons (Title, Dialog).
        function scaleNamedSafe(target, names, desiredScale, minGap) {
            if (typeof target.names != "Object" || target.names === null) {
                return;
            }
            var tw = target.width;
            var th = target.height;
            var items = [];
            for (var i = 0; i < names.count; ++i) {
                var b = target.names[names[i]];
                if (b !== void && isvalid b && b instanceof "ButtonLayer" && b.Butt_imageLoaded) {
                    items.add(b);
                }
            }
            if (items.count == 0) {
                return;
            }
            var s = desiredScale;
            for (var i = 0; i < items.count; ++i) {
                var a = items[i];
                var acx = a.left + a.width * 0.5;
                var acy = a.top + a.height * 0.5;
                if (a.width > 0) {
                    s = min(s, max(1.0, (tw - 8) / a.width));
                }
                if (a.height > 0) {
                    s = min(s, max(1.0, (th - 8) / a.height));
                }
                for (var j = i + 1; j < items.count; ++j) {
                    var b = items[j];
                    var bcx = b.left + b.width * 0.5;
                    var bcy = b.top + b.height * 0.5;
                    var dx = global.Math.abs(acx - bcx);
                    var dy = global.Math.abs(acy - bcy);
                    var halfW = (a.width + b.width) * 0.5;
                    var halfH = (a.height + b.height) * 0.5;
                    if (halfW > 0 && halfH > 0) {
                        var sx = (dx - minGap) / halfW;
                        var sy = (dy - minGap) / halfH;
                        var pairMax = max(sx, sy);
                        if (pairMax >= 1.0 && pairMax < s) {
                            s = pairMax;
                        } else if (pairMax < 1.0 && (dx < halfW + minGap && dy < halfH + minGap)) {
                            s = 1.0;
                        }
                    }
                }
            }
            if (s < 1.04) {
                return;
            }
            for (var i = 0; i < items.count; ++i) {
                var b = items[i];
                var ow = b.width;
                var oh = b.height;
                var nw = int(ow * s + 0.5);
                var nh = int(oh * s + 0.5);
                if (scaleButton(b, nw, nh)) {
                    var nx = clamp(b.left - (nw - ow) \ 2, 4, tw - nw - 4);
                    var ny = clamp(b.top - (nh - oh) \ 2, 4, th - nh - 4);
                    b.setPos(nx, ny);
                }
            }
            global.Debug.message("[TouchUI] scaled group(" + items.count + ") x" + s);
        }

        // 6. Generic collision-safe small-icon expander for Option / Save-Load / Backlog / Extra.
        function expandSmallButtons(target, widgets) {
            var tw = target.width;
            var th = target.height;
            if (tw <= 0 || th <= 0) {
                return;
            }
            var rects = [];
            for (var i = 0; i < widgets.count; ++i) {
                var w = widgets[i];
                if (!isvalid w || !w.visible) {
                    continue;
                }
                var isBtn = (typeof global.ButtonLayer == "Object" && w instanceof "ButtonLayer");
                var isSld = (typeof global.SliderLayer == "Object" && w instanceof "SliderLayer");
                if (!isBtn && !isSld) {
                    continue;
                }
                if (isBtn && (!w.enabled || (typeof w.eventTransparent != "undefined" && w.eventTransparent) || w.hitThreshold >= 256)) {
                    continue;
                }
                rects.add(%[obj: w, isBtn: isBtn, l: w.left, t: w.top, r: w.left + w.width, b: w.top + w.height]);
            }

            var margin = 4;
            var expandedCount = 0;
            for (var i = 0; i < rects.count; ++i) {
                var me = rects[i];
                if (!me.isBtn) {
                    continue;
                }
                var btn = me.obj;
                var ow = btn.width;
                var oh = btn.height;
                if (!btn.Butt_imageLoaded || typeof btn.__touchScaled != "undefined") {
                    continue;
                }
                if (ow < 14 || oh < 14 || (ow >= 58 && oh >= 48)) {
                    continue;
                }

                var cx = me.l + ow * 0.5;
                var cy = me.t + oh * 0.5;
                var maxScale = 1.30;
                var edgeX = min(cx - 2, tw - 2 - cx);
                var edgeY = min(cy - 2, th - 2 - cy);
                if (edgeX > 0) maxScale = min(maxScale, (edgeX * 2.0) / ow);
                if (edgeY > 0) maxScale = min(maxScale, (edgeY * 2.0) / oh);

                for (var j = 0; j < rects.count; ++j) {
                    if (i == j) continue;
                    var o = rects[j];
                    var ocx = (o.l + o.r) * 0.5;
                    var ocy = (o.t + o.b) * 0.5;
                    var ow2 = (o.r - o.l) * 0.5;
                    var oh2 = (o.b - o.t) * 0.5;
                    var dx = global.Math.abs(cx - ocx) - ow2 - margin;
                    var dy = global.Math.abs(cy - ocy) - oh2 - margin;
                    if (dx < ow * maxScale * 0.5 && dy < oh * maxScale * 0.5) {
                        var sx = dx / (ow * 0.5);
                        var sy = dy / (oh * 0.5);
                        var cap = max(sx, sy);
                        if (cap < maxScale) {
                            maxScale = cap;
                        }
                    }
                }
                if (maxScale >= 1.10) {
                    var nw = int(ow * maxScale + 0.5);
                    var nh = int(oh * maxScale + 0.5);
                    if (scaleButton(btn, nw, nh)) {
                        var nx = clamp(me.l - (nw - ow) \ 2, 2, tw - nw - 2);
                        var ny = clamp(me.t - (nh - oh) \ 2, 2, th - nh - 2);
                        btn.setPos(nx, ny);
                        me.l = nx;
                        me.t = ny;
                        me.r = nx + nw;
                        me.b = ny + nh;
                        ++expandedCount;
                    }
                }
            }
            if (expandedCount > 0) {
                global.Debug.message("[TouchUI] expanded " + expandedCount + " small controls");
            }
        }

        function processLoadedUi(target, elm) {
            if (target === void || target === null || typeof target != "Object" || !isvalid target) {
                return;
            }
            var tag = getStorageTag(elm);
            var widgets = collectWidgets(target);
            for (var i = 0; i < widgets.count; ++i) {
                hardenWidget(widgets[i]);
            }

            if (tag == "message" || tag.indexOf("message") == 0) {
                optimizeMessage(target);
            } else if (tag == "title" || tag.indexOf("title") == 0) {
                scaleNamedSafe(target, ["start", "load", "continue", "option", "extra", "exit"], 1.16, 8);
            } else if (tag == "dialog" || tag.indexOf("dialog") == 0) {
                scaleNamedSafe(target, ["yes", "no"], 1.20, 16);
                scaleNamedSafe(target, ["chk"], 1.28, 8);
            } else {
                expandSmallButtons(target, widgets);
            }
        }
    }

    global.__TouchUiMgr = __TouchUiMgr;
    var mgr = global.__TouchUi = new global.__TouchUiMgr();

    // 7. Hook global.uiloadWithFuncTable to apply optimizations automatically on every screen.
    if (typeof global.uiloadWithFuncTable == "Object") {
        global.__TouchUiOrigUiloadWithFuncTable = global.uiloadWithFuncTable;
        global.uiloadWithFuncTable = function(target, elm, funcs) {
            var res = global.__TouchUiOrigUiloadWithFuncTable(target, elm, funcs);
            try {
                global.__TouchUi.processLoadedUi(target, elm);
            } catch (e) {
                global.Debug.message("[TouchUI] uiload hook error: " + e.message);
            }
            return res;
        } incontextof global;
    }

    // Also harden any message layers already loaded prior to hook install.
    try {
        if (typeof global.kag == "Object" && kag !== null && isvalid kag) {
            var pages = [kag.fore.messages, kag.back.messages];
            for (var p = 0; p < pages.count; ++p) {
                var arr = pages[p];
                if (arr !== void) {
                    for (var m = 0; m < arr.count; ++m) {
                        var ml = arr[m];
                        if (ml !== void && isvalid ml && typeof ml.buttons == "Object" && ml.buttons !== null) {
                            var ws = mgr.collectWidgets(ml);
                            if (ws.count > 0) {
                                for (var k = 0; k < ws.count; ++k) {
                                    mgr.hardenWidget(ws[k]);
                                }
                                mgr.optimizeMessage(ml);
                            }
                        }
                    }
                }
            }
        }
    } catch (e) {
        global.Debug.message("[TouchUI] pre-existing message scan error: " + e.message);
    }

    // 8. Native Android HUD bridge helpers.
    global.__TouchUiAction = function(action) {
        try {
            if (typeof global.kag != "Object" || kag === null || !isvalid kag) {
                return;
            }
            if (typeof global.clickMenuItem == "Object") {
                switch (action) {
                    case "prev": clickMenuItem("goBackMenuItem"); return;
                    case "next": clickMenuItem("goNextMenuItem"); return;
                    case "vreplay": clickMenuItem("voiceReplayMenuItem"); return;
                    case "title": clickMenuItem("goToStartMenuItem"); return;
                    case "hide": clickMenuItem("rightClickMenuItem"); return;
                    case "save": clickMenuItem("storeMenu"); return;
                    case "load": clickMenuItem("restoreMenu"); return;
                    case "qsave": clickMenuItem("quickStoreMenu"); return;
                    case "qload": clickMenuItem("quickRestoreMenu"); return;
                    case "auto": clickMenuItem("autoModeMenuItem"); return;
                    case "skip": clickMenuItem("skipToNextStopMenuItem"); return;
                    case "backlog": clickMenuItem("showHistoryMenuItem"); return;
                    case "option": clickMenuItem("configMenuItem"); return;
                }
            }
            if (typeof global.SystemAction == "Object" && typeof SystemAction[action] == "Object") {
                SystemAction[action]([action, 0, 0]);
            }
        } catch (e) {
            global.Debug.message("[TouchUI] action error (" + string(action) + "): " + e.message);
        }
    } incontextof global;

    global.__TouchUiGetState = function() {
        var bits = 0;
        try {
            if (typeof global.kag != "Object" || kag === null || !isvalid kag) {
                return 0;
            }
            if (kag.autoMode) {
                bits |= 1;
            }
            var skipStop = (typeof global.SKIP_STOP != "undefined") ? global.SKIP_STOP : 2;
            if (kag.skipMode >= skipStop) {
                bits |= 2;
            }
            if (kag.historyShowing) {
                bits |= 4;
            }
        } catch (e) { }
        return bits;
    } incontextof global;

    global.Debug.message("[TouchUI] installed (SliderJumpMode=1, UI hooks active)");
}
)TOUCHUI";
