#include "ncbind.hpp"

#define NCB_MODULE_NAME TJS_W("win32dialog.dll")

static void InitPlugin_WIN32Dialog() {
    TVPExecuteScript(TJS_W(R"TJS(
class WIN32Dialog {
    const MB_OK = 0x00000000;
    const MB_OKCANCEL = 0x00000001;
    const MB_ABORTRETRYIGNORE = 0x00000002;
    const MB_YESNOCANCEL = 0x00000003;
    const MB_YESNO = 0x00000004;
    const MB_RETRYCANCEL = 0x00000005;
    const MB_CANCELTRYCONTINUE = 0x00000006;

    const MB_ICONHAND = 0x00000010;
    const MB_ICONSTOP = 0x00000010;
    const MB_ICONERROR = 0x00000010;
    const MB_ICONQUESTION = 0x00000020;
    const MB_ICONEXCLAMATION = 0x00000030;
    const MB_ICONWARNING = 0x00000030;
    const MB_ICONASTERISK = 0x00000040;
    const MB_ICONINFORMATION = 0x00000040;

    const MB_DEFBUTTON1 = 0x00000000;
    const MB_DEFBUTTON2 = 0x00000100;
    const MB_DEFBUTTON3 = 0x00000200;
    const MB_DEFBUTTON4 = 0x00000300;

    const MB_APPLMODAL = 0x00000000;
    const MB_SYSTEMMODAL = 0x00001000;
    const MB_TASKMODAL = 0x00002000;
    const MB_HELP = 0x00004000;
    const MB_SETFOREGROUND = 0x00010000;
    const MB_DEFAULT_DESKTOP_ONLY = 0x00020000;
    const MB_TOPMOST = 0x00040000;
    const MB_RIGHT = 0x00080000;

    const IDOK = 1;
    const IDCANCEL = 2;
    const IDABORT = 3;
    const IDRETRY = 4;
    const IDIGNORE = 5;
    const IDYES = 6;
    const IDNO = 7;
    const IDCLOSE = 8;
    const IDHELP = 9;
    const IDTRYAGAIN = 10;
    const IDCONTINUE = 11;

    const ICC_USEREX_CLASSES = 0x00000200;
    const WHITE_BRUSH = 0;
    const BLACK_BRUSH = 4;

    function WIN32Dialog(owner = null) {}
    function finalize() {}

    function messageBox(a, b, c, d) {
        var text, caption, type;
        if (typeof a == "String") {
            text = a;
            caption = b;
            type = c;
        } else {
            text = b;
            caption = c;
            type = d;
        }
        if (caption === void || caption === null)
            caption = (typeof global.System == "Object") ? System.title : "";
        if (type === void || type === null)
            type = 0;
        var btn = (+type) & 0x0F;
        var labels, ids;
        if (btn == 1) {
            labels = ["OK", "Cancel"];
            ids = [1, 2];
        } else if (btn == 2) {
            labels = ["Abort", "Retry", "Ignore"];
            ids = [3, 4, 5];
        } else if (btn == 3) {
            labels = ["Yes", "No", "Cancel"];
            ids = [6, 7, 2];
        } else if (btn == 4) {
            labels = ["Yes", "No"];
            ids = [6, 7];
        } else if (btn == 5) {
            labels = ["Retry", "Cancel"];
            ids = [4, 2];
        } else if (btn == 6) {
            labels = ["Cancel", "Try Again", "Continue"];
            ids = [2, 10, 11];
        } else {
            labels = ["OK"];
            ids = [1];
        }
        var r = System.inform(string(text), string(caption), labels);
        if (typeof r == "Integer" && r >= 0 && r < ids.count)
            return ids[r];
        return ids[ids.count - 1];
    }

    function initCommonControlsEx(flags = 0) { return true; }
    function chooseColor(win = null, opt = void) { return false; }

    function store(header = void, items = void) {}
    function open(win = null) { return 2; }
    function close(res = 2) {}
    function modeless(win = null) { return false; }
    function isValid() { return false; }
    function getItem(id) { return 0; }
    function setItemText(id, text) {}
    function getItemText(id) { return ""; }
    function setItemEnabled(id, en) {}
    function setItemInt(id, val) {}
    function getItemInt(id) { return 0; }
    function sendItemMessage(id, msg, wp = 0, lp = 0) { return 0; }
    function setPos(x, y) {}
    function setSize(w, h) {}

    class Header {
        function Header(dic = void) {}
        function store(dic = void) {}
    }
    class Items {
        function Items(dic = void) {}
        function store(dic = void) {}
    }
    class Blob {
        function Blob(arg = void) {}
    }
    class Bitmap {
        function Bitmap(layer = void) {}
    }
    class SolidBrush {
        function SolidBrush(color = 0) {}
    }
}
)TJS"));
}

NCB_PRE_REGIST_CALLBACK(InitPlugin_WIN32Dialog);
