"""화면 자동 검증. 시험용 창만 대상으로 하고 사용자의 창, 설정, 포커스를 바꾸지 않음.
사용법: python tests/ui_tests.py <빌드 폴더> [light|dark]   (Pillow 필요)"""
import ctypes as C, json, os, shutil, subprocess, sys, tempfile, time, winreg as R
from ctypes import wintypes as W
from PIL import Image

U, G = C.WinDLL('user32', use_last_error=True), C.WinDLL('gdi32')
U.SetProcessDpiAwarenessContext(C.c_void_p(-4))
U.SendMessageTimeoutW.argtypes = [W.HWND, W.UINT, C.c_size_t, C.c_ssize_t, W.UINT, W.UINT, C.c_void_p]
U.PostMessageW.argtypes = [W.HWND, W.UINT, C.c_size_t, C.c_ssize_t]
U.FindWindowW.restype = U.GetWindowDC.restype = U.GetForegroundWindow.restype = W.HWND
for f in ('CreateCompatibleDC', 'CreateCompatibleBitmap', 'SelectObject'): getattr(G, f).restype = C.c_void_p
B = os.path.abspath(sys.argv[1]); THEME = sys.argv[2] if len(sys.argv) > 2 else 'light'
OUT = os.path.join(os.path.dirname(B), 'ui-' + THEME); shutil.rmtree(OUT, ignore_errors=True); os.makedirs(OUT)
DIR = tempfile.mkdtemp(prefix='duruduru-ui-'); DATA = os.path.join(DIR, 'data.json')
ED, QK, CT, TS, MN = 'duruduru-test.editor', 'duruduru-test.quick', 'duruduru-test.control', 'duruduru-test.toast', 'duruduru.menu'
fails = n = 0

def check(name, ok, extra=''):
    global fails, n
    n += 1
    if not ok: fails += 1; print('FAIL', name, extra)
def wait(f, t=5):
    e = time.time() + t
    while time.time() < e:
        r = f()
        if r: return r
        time.sleep(.03)
    return None
def find(cls, vis=True): return next(iter(finds(cls, vis)), None)
def finds(cls, vis=True):
    out = []
    @C.WINFUNCTYPE(C.c_bool, W.HWND, W.LPARAM)
    def cb(h, _):
        b = C.create_unicode_buffer(99); U.GetClassNameW(h, b, 99); p = W.DWORD(); U.GetWindowThreadProcessId(h, C.byref(p))
        if b.value == cls and p.value == app.pid and (not vis or U.IsWindowVisible(h)): out.append(h)
        return True
    U.EnumWindows(cb, 0); return out
def finds_kid():
    out = []
    @C.WINFUNCTYPE(C.c_bool, W.HWND, W.LPARAM)
    def cb(h, _):
        p = W.DWORD(); U.GetWindowThreadProcessId(h, C.byref(p))
        if p.value == kid.pid and U.IsWindowVisible(h): out.append(h)
        return True
    U.EnumWindows(cb, 0); return sorted(out)
def send(h, m, w=0, l=0): r = C.c_size_t(); U.SendMessageTimeoutW(h, m, w, l, 2, 5000, C.byref(r)); return r.value
class View:
    def __init__(s, cls, h=None):
        s.h = h or wait(lambda: find(cls)); s.cls = cls
        if not s.h: raise RuntimeError(f'창 없음: {cls}')
        s.load()
    def load(s):
        send(s.h, 0x8000 + 200); s.H, s.T, s.E = {}, [], None
        for x in open(os.path.join(DIR, 'dump.txt'), encoding='utf-8-sig').read().split('\n'):
            p = x.split('\t')
            if p[0] == 'H': s.H[p[1]] = tuple(map(int, p[2:6]))
            if p[0] == 'T': s.T.append(p[1]); s.cut = getattr(s, 'cut', []); len(p) > 2 and s.cut.append(p[1])
            if p[0] == 'E': s.E = (p[1], p[2], int(p[3]))
        return s
    def has(s, t): s.load(); return any(t in x for x in s.T)
    def ids(s, pre): s.load(); return [k for k in s.H if k.startswith(pre)]
    def pt(s, i, fx=.5, fy=.5): x, y, w, h = s.load().H[i]; return int(x + w * fx), int(y + h * fy)
    def mouse(s, m, p, w=0): send(s.h, m, w, (p[1] & 0xffff) << 16 | (p[0] & 0xffff))
    def click(s, i, fx=.5, fy=.5): p = s.pt(i, fx, fy); s.mouse(0x201, p, 1); s.mouse(0x202, p); time.sleep(.02)
    def drag(s, a, b, steps=6, drop=True):
        s.mouse(0x201, a, 1)
        for k in range(1, steps + 1): s.mouse(0x200, (a[0] + (b[0] - a[0]) * k // steps, a[1] + (b[1] - a[1]) * k // steps), 1)
        if drop: s.mouse(0x202, b); time.sleep(.02)
    def key(s, vk): send(s.h, 0x100, vk); time.sleep(.02)
    def type(s, i, t, enter=True):
        s.click(i); e = wait(lambda: s.load().E)
        if not e: return check('입력란 열기 ' + i, False)
        send(e[2], 0xB1, 0, -1)
        b = C.create_unicode_buffer(t); send(e[2], 0xC2, 1, C.addressof(b)); 
        if enter: send(e[2], 0x100, 13)
        time.sleep(.03)
    def shot(s, name):
        time.sleep(.05); r = W.RECT(); U.GetWindowRect(s.h, C.byref(r)); w, h = r.right - r.left, r.bottom - r.top
        d = U.GetWindowDC(s.h); G.CreateCompatibleBitmap.argtypes = [C.c_void_p, C.c_int, C.c_int]; m = C.c_void_p(G.CreateCompatibleDC(C.c_void_p(d))); b = C.c_void_p(G.CreateCompatibleBitmap(d, w, h)); G.SelectObject(m, b)
        U.PrintWindow(s.h, m, 2)
        class BI(C.Structure): _fields_ = [('a', W.DWORD), ('w', C.c_long), ('h', C.c_long), ('p', W.WORD), ('c', W.WORD), ('z', W.DWORD * 6)]
        i = BI(40, w, -h, 1, 32); buf = C.create_string_buffer(w * h * 4); G.GetDIBits(m, b, 0, h, buf, C.byref(i), 0)
        Image.frombuffer('RGB', (w, h), buf, 'raw', 'BGRX', 0, 1).save(os.path.join(OUT, name + '.png'))
        G.DeleteObject(b); G.DeleteDC(m); U.ReleaseDC(s.h, W.HDC(d))
def wheel(v, d, x=1000, y=300):
    # 화면 오른쪽 칸을 스크롤. d가 음수면 아래로
    r = W.RECT(); U.GetWindowRect(W.HWND(v.h), C.byref(r)); [send(v.h, 0x20A, (d & 0xffff) << 16, (r.top + y) << 16 | (r.left + x) & 0xffff) for _ in range(5)]; v.load()
def hot(k): send(find(CT, False), 0x312, k); time.sleep(.05)
def menu(i):
    m = View(MN); it = [k for k in m.H if k.startswith('i')]
    if i >= len(it): return check('메뉴 항목', False)
    m.click(it[i]); time.sleep(.03)
def data(): return json.load(open(DATA, encoding='utf-8'))
def vis(h): r = W.RECT(); C.WinDLL('dwmapi').DwmGetWindowAttribute(W.HWND(h), 9, C.byref(r), 16); return r.left, r.top, r.right, r.bottom
def noreg():
    for k in (r'\Explorer\StartupApproved\Run', r'\Explorer\StartupApproved', r'\Explorer', r'\Run', ''):
        try: R.DeleteKey(R.HKEY_CURRENT_USER, r'Software\duruduru-test' + k)
        except FileNotFoundError: pass
def start(*a): return subprocess.Popen([os.path.join(B, 'duruduru_uitest.exe'), *a], env=ENV)
class Other:
    """다시 실행된 시험용 앱. 직접 시작한 프로세스가 아니므로 번호로 다룸"""
    def __init__(s, h): p = W.DWORD(); U.GetWindowThreadProcessId(h, C.byref(p)); s.pid = p.value; s.k = C.WinDLL('kernel32'); s.k.OpenProcess.restype = W.HANDLE; s.p = W.HANDLE(s.k.OpenProcess(0x100001, False, s.pid))
    def poll(s): return None if s.k.WaitForSingleObject(s.p, 0) else 0
    def kill(s): s.k.TerminateProcess(s.p, 0)
    def wait(s): s.k.WaitForSingleObject(s.p, 5000)

kid = subprocess.Popen([os.path.join(B, 'win_tests.exe'), 'child', '115'])
time.sleep(.6)
ENV = {**os.environ, 'DD_TEST_DIR': DIR, 'DD_TEST_PID': str(kid.pid), 'DD_THEME': THEME}
app = start(); fg = U.GetForegroundWindow()
def main():
    e = View(ED)
    # 처음 실행하면 도움말을 한 번 자동으로 표시
    check('첫 실행 도움말', e.has('1. 자리 만들기') and e.has('3. 적용하기')); e.shot('64-help-start'); check('도움말만 보고는 레이아웃 없음', data()['layouts'] == [])
    for i in range(1, 6): e.click(f'd:t{i}'); check(f'도움말 {i}', len(e.load().T) > 8 and 'd:done' in e.H); e.shot(f'{64 + i}-help-{i}')
    e.click('d:t3'); check('도움말에 현재 단축키', e.has('Ctrl+Alt+Shift+A'), e.T); e.click('d:done'); check('도움말 닫기', not e.has('배치 적용')); e.key(0x70); check('F1로 열기', e.has('1. 자리 만들기')); hot(4); check('도움말 중 단축키 실행', bool(find(QK)) and not e.has('1. 자리 만들기')); hot(4)
    e.click('find'); f = wait(lambda: e.load().E); send(f[2], 0x100, 0x70); check('입력 중 F1', e.has('1. 자리 만들기')); e.key(27)
    e.click('help'); check('버튼으로 열기', e.has('1. 자리 만들기')); e.key(27); check('Esc로 닫기', not e.has('1. 자리 만들기'))
    mons = [k for k in e.H if k.startswith('t') and k.endswith('0')]
    check('시험 창 5개', e.has('5개')); check('목록에 위치 문구 없음', not e.has('왼쪽 위') and e.has('dd 다른 창'), e.T); check('첫 안내', e.has('기본 배치로 시작하세요')); e.shot('01-first')
    # 기본 배치, 창 넣기, 적용, 복원
    e.click(mons[0]); ar = e.ids('ar'); check('영역 2개', len(ar) == 2, ar)
    win = e.ids('w'); win = [k for k in win if k[1:].isdigit()]; hw = [int(k[1:]) for k in win]
    e.drag(e.pt(win[0], .3), e.pt(ar[1])); check('끌어 넣기', e.has('적용을 누르면'))
    e.click('p' + win[1][1:]); menu(1)
    before = [vis(h) for h in hw]; e.shot('02-assigned'); e.click('apply'); time.sleep(.1)
    after = [vis(h) for h in hw]; check('창 2개 이동', sum(a != b for a, b in zip(before, after)) == 2, (before, after)); check('결과 알림', e.has('창 2개를 배치했습니다'))
    e.shot('03-applied'); b = e.load().H; check('복원과 적용 나란히', b['restore'][1] == b['apply'][1] and b['restore'][0] + b['restore'][2] <= b['apply'][0] and b['restore'][0] > b['zr'][0]); e.click('s:undo'); time.sleep(.1); check('되돌리기', [vis(h) for h in hw] == before)
    e.click('apply')
    # 저장과 형식
    check('저장 전 레이아웃 없음', data()['layouts'] == []); e.click('save'); check('저장됨 표시', e.has('저장됨')); d = data()
    check('형식 버전', d['version'] == 1 and len(d['layouts'][0]['areas']) == 2); check('창 제목 미저장', 'dd ' not in open(DATA, encoding='utf-8').read())
    # 수치, 비율
    e.click(e.ids('sel')[0]); e.type('f2', '1000'); check('너비 입력', e.has('1000 ×') or e.has('1000')); e.type('f0', '99999'); check('범위 안내', e.has('화면 안에 들어가도록'))
    e.shot('04-numbers'); e.type('pw', '40'); check('비율 입력', e.has('40')); e.click('rw2'); e.type('f2', 'abc'); check('숫자 안내', e.has('숫자로 입력하세요'))
    # 영역 드래그와 크기 조절, 그리기
    a0 = e.ids('ar')[0]; r0 = e.load().H[a0]; e.drag(e.pt(a0), (e.pt(a0)[0] + 60, e.pt(a0)[1] + 40)); e.load()
    if 'h10' in e.H: p = e.pt('h10'); e.drag(p, (p[0] - 60, p[1] - 60)); check('크기 조절', e.load().H != r0)
    e.click('canvas', .01, .01); e.click('draw'); check('그리기 켜짐', 'h10' not in e.load().H)
    x, y, w, h = e.H['canvas']; k = len(e.ids('ar')); p1, p2 = (x + 60, y + 240), (x + 200, y + 400); e.drag(p1, p2, drop=False); e.shot('05-draw'); e.mouse(0x202, p2); check('영역 그리기', len(e.ids('sel')) == 3, len(e.ids('sel')))
    e.click('amore'); m = View(MN); m.shot('06-menu'); menu(0); check('영역 삭제', len(e.ids('sel')) == 2); e.click('s:back'); check('편집 되돌리기', len(e.ids('sel')) == 3)
    e.click('amore'); menu(0)
    # 수치로 추가
    e.click('addnum'); e.type('d:n2', '50', False); e.click('d:b0'); check('수치 오류', e.has('이상이어야 합니다')); e.shot('07-addnum'); e.type('d:n2', '640'); check('수치 추가', len(e.ids('sel')) == 3)
    # 창 상세
    e.click('addwin'); e.shot('08-pick'); p = e.ids('d:p'); e.click(p[-1]); e.click('d:b0'); check('창 추가', len(e.ids('sm')) == 1)
    e.click(e.ids('sm')[0]); View(MN).shot('09-slot-menu'); menu(2); check('자동 연결 설정', e.has('제목에 들어 있는 단어')); e.type(e.ids('sk')[0], '보고서'); e.shot('10-detail')
    e.click(e.ids('sm')[0]); menu(1); check('연결 해제', e.has('제목에 ‘보고서’'))
    # 이름, 다른 이름으로 저장
    e.click('layouts'); View(MN).shot('11-layout-menu'); menu(4); e.type('d:name', '회의', True); check('다른 이름으로 저장', len(data()['layouts']) == 2 and e.has('회의')); check('저장됨', e.has('저장됨'))
    # 설정
    e.click('settings'); check('단축키 표시', e.has('빠른 배치 열기')); e.shot('12-settings')
    c = find(CT, False); e.click('kc:0'); check('입력 대기', e.has('새 단축키를 누르세요')); send(c, 0x8002, 4, ord('K')); check('조합 안내', e.has('Ctrl 또는 Alt')); send(c, 0x8002, 7, ord('W')); check('중복 안내', e.has('에서 쓰고 있습니다')); e.shot('13-capture')
    send(c, 0x8002, 7, 0x87); check('단축키 저장', data()['settings']['hotkeys']['apply'] == {'mods': 7, 'vk': 0x87})
    held = [i for i in range(9) if U.RegisterHotKey(None, 700, 7, 0x86)][:1]; e.click('kc:1'); send(c, 0x8002, 7, 0x86); check('다른 프로그램 충돌', not held or e.has('다른 프로그램이 쓰고 있습니다')); U.UnregisterHotKey(None, 700); e.key(27)
    e.click('d:t2'); e.type('d:hist', '99'); check('횟수 범위', data()['settings']['history'] == 50); e.shot('14-general')
    # 자동 실행: 시험용 레지스트리 위치만 사용. 창으로 돌아올 때(WM_SETFOCUS) 다시 읽는지 확인
    noreg(); off, op = 'Windows 설정에서 꺼져 있습니다', os.path.join(DIR, 'opened.txt')
    def reg():
        try: return R.QueryValueEx(R.OpenKey(R.HKEY_CURRENT_USER, r'Software\duruduru-test\Run'), 'duruduru-test')[0]
        except FileNotFoundError: return None
    def win(v, kind=R.REG_BINARY):
        with R.CreateKey(R.HKEY_CURRENT_USER, r'Software\duruduru-test\Explorer\StartupApproved\Run') as k: R.SetValueEx(k, 'duruduru-test', 0, kind, v)
        send(e.h, 7)
    def lit():
        x, y = e.pt('d:boot', 24 / 34); r, p = W.RECT(), W.POINT(0, 0); U.GetWindowRect(W.HWND(e.h), C.byref(r)); U.ClientToScreen(W.HWND(e.h), C.byref(p)); e.shot('14-boot')
        return Image.open(os.path.join(OUT, '14-boot.png')).getpixel((x + p.x - r.left, y + p.y - r.top)) == (255, 255, 255)
    send(e.h, 7); check('자동 실행 꺼짐', not lit() and not e.has(off)); e.click('d:boot'); check('자동 실행 켜기', lit() and '--tray' in (reg() or '') and not os.path.exists(op))
    win(b'\2' + bytes(11)); check('Windows에서 켜짐', lit() and not e.has(off)); win(b'\3' + bytes(11)); check('Windows에서 꺼짐', not lit() and e.has(off)); e.shot('14-boot-off')
    e.click('d:boot'); check('켜면 Windows 설정 열기', os.path.exists(op) and not lit() and e.has(off) and bool(reg())); os.remove(op); os.mkdir(op); e.click('d:boot'); t = wait(lambda: find(TS)); check('설정을 열지 못하면 안내', bool(t) and View(TS, t).has('자동 실행을 바꾸지 못했습니다')); os.rmdir(op); e.load()
    for v, kind in ((b'\3', R.REG_BINARY), (b'\3' + bytes(20), R.REG_BINARY), ('3', R.REG_SZ)): win(v, kind); check(f'모르는 형식은 등록 여부로 표시 {len(v)}', lit() and not e.has(off))
    e.click('d:boot'); check('자동 실행 끄기', not lit() and reg() is None); win(b'\3' + bytes(11)); check('등록이 없으면 꺼짐', not lit() and not e.has(off)); e.click('d:boot'); check('등록 후에도 Windows에서 꺼짐이면 설정 열기', os.path.exists(op) and e.has(off)); noreg(); os.remove(op)
    e.click('d:t4'); v = open(os.path.join(os.path.dirname(__file__), '../src/app/version.h'), encoding='utf-8').read().split('DD_VERSION "')[1].split('"')[0]; check('버전 표시', e.has('버전 ' + v) and e.has('오픈소스 라이선스')); b = e.H; check('맨 아래 항목', b['d:t4'][1] == max(b[k][1] for k in b if k.startswith('d:t'))); e.shot('71-about')
    for i, t in ((1, 'Copyright (c) Microsoft'), (2, 'Inno Setup License')): e.click(f'd:lic{i}'); check(f'라이선스 전문 {i}', e.has(t) and 'd:licback' in e.H); e.shot(f'{71 + i}-license-{i}'); r = W.RECT(); U.GetWindowRect(W.HWND(e.h), C.byref(r)); y0 = e.H['d:licback'][1]; [send(e.h, 0x20A, (0x10000 - 1200) << 16, (r.top + 400) << 16 | (r.left + 700) & 0xffff) for _ in range(40)]; check(f'전문 스크롤 {i}', e.load().H.get('d:licback', (0, -9999))[1] < y0); e.shot(f'{73 + i}-license-end-{i}'); [send(e.h, 0x20A, 1200 << 16, (r.top + 400) << 16 | (r.left + 700) & 0xffff) for _ in range(40)]; e.click('d:licback'); check('목록으로', 'd:lic2' in e.load().H)
    e.click('d:lic1'); e.click('d:t2'); e.click('d:t4'); check('다시 열면 목록', 'd:lic1' in e.load().H); e.click('d:done')
    for i, fx, fy in (('x 버튼', .5, .5), ('바깥', .02, .5)): e.click('settings'); e.click('d:bg', .5, .04); check(f'설정 안쪽은 유지: {i}', 'd:done' in e.load().H); e.click('d:x' if i == 'x 버튼' else 'd:dim', fx, fy); check(f'{i} 눌러 설정 닫기', 'd:done' not in e.load().H)
    for i in ('help', 'licon', 'addnum', 'addwin'): e.click(i); e.click('d:bg', .5, .04); check(f'안쪽은 유지: {i}', 'd:bg' in e.load().H); e.click('d:dim', .02, .5); check(f'바깥 눌러 닫기: {i}', 'd:bg' not in e.load().H)
    e.type('find', '최소', False); check('창 찾기', e.has('1개')); e.type('find', '', False); check('찾기 해제', e.has('5개'))
    # 빠른 배치: 등록 번호는 1 적용, 2 복원, 3 열기, 4 빠른 배치
    hot(4); q = View(QK); check('빠른 배치', q.has('창 고르기')); q.shot('15-quick'); q.key(40); q.key(40); q.key(ord('B')); check('글자로 넣기', any('개 배치' in t for t in q.load().T)); q.shot('16-quick-put')
    lay = q.ids('l'); check('레이아웃 2개', len([k for k in lay if k[1:].isdigit()]) == 2, lay); q.key(13); time.sleep(.1); check('배치 후 닫힘', not find(QK))
    hot(4); check('다시 열기', bool(wait(lambda: find(QK)))); hot(4); check('같은 키로 닫기', not find(QK)); hot(2); hot(2)
    # 저장하지 않은 변경 확인
    e.load(); e.click(e.ids('sel')[0]); e.type('f3', '500'); check('저장 버튼', 'save' in e.load().H); e.click('layouts'); menu(0)
    if e.has('변경한 내용을 저장할까요'): e.shot('17-guard'); e.click('d:b2')
    else: e.click('layouts'); menu(1); check('저장 확인', e.has('변경한 내용을 저장할까요')); e.shot('17-guard'); e.click('d:b2')
    # 대화 상자가 열린 상태의 단축키
    e.click('settings'); hot(4); check('설정 중 단축키 실행', bool(find(QK)) and not e.has('빠른 배치 열기')); hot(4)
    e.click('addnum'); hot(4); check('답이 필요한 대화 상자 유지', not find(QK) and e.has('수치로 영역 추가')); e.key(27)
    # 작은 크기
    U.SetWindowPos(e.h, 0, 0, 0, 940, 560, 0x16); time.sleep(.1); e.shot('18-small'); e.load(); cap = e.H['help']; check('작은 창 버튼 겹침 없음', cap[0] > e.H['layouts'][0] + e.H['layouts'][2])
    e.click('help'); e.shot('70-help-small'); e.key(27)
    # 복원과 적용은 오른쪽 칸 맨 아래에 고정되고, 목록을 스크롤해도 움직이지 않음
    foot = lambda: e.load().H['apply']; f0 = foot(); zx = e.H['zr'][0]; ch = e.H['canvas']; r = W.RECT(); U.GetWindowRect(W.HWND(e.h), C.byref(r)); o0 = e.H['amon']
    check('오른쪽 칸 맨 아래', f0[0] > zx and f0[1] > 450 and not e.has('설정'), f0)
    [send(e.h, 0x20A, (0x10000 - 1200) << 16, (r.top + 300) << 16 | (r.left + 800) & 0xffff) for _ in range(5)]; check('스크롤해도 고정', foot() == f0 and e.H.get('amon', (0, -999))[1] < o0[1], (foot(), f0)); check('목록과 겹침 없음', all(e.H[k][1] + e.H[k][3] <= f0[1] for k in e.H if e.H[k][0] > zx + 10 and k not in ('restore', 'apply', 'zr') and e.H[k][1] > 60), {k: v for k, v in e.H.items() if v[0] > zx}); e.shot('76-foot-small'); [send(e.h, 0x20A, 1200 << 16, (r.top + 300) << 16 | (r.left + 800) & 0xffff) for _ in range(5)]
    U.SetWindowPos(e.h, 0, 0, 0, 1280, 780, 0x16)
    # 닫기, 중복 실행, 재시작
    mem = lambda: int(subprocess.run(['powershell', '-NoProfile', '-c', f'(Get-Process -Id {app.pid}).PrivateMemorySize64'], capture_output=True, text=True).stdout)
    m1 = mem(); e.click('w:x'); check('트레이로 숨김', not find(ED) and app.poll() is None); ts = finds(TS); check('상주 안내', any(View(TS, h).has('계속 실행 중') for h in ts)); [View(TS, h).shot(f'19-toast{i}') for i, h in enumerate(ts)]; m2 = mem()
    print(f'메모리(전용): 표시 {m1/1048576:.1f}MB, 숨김 {m2/1048576:.1f}MB')
    s = start(); check('중복 실행 종료', s.wait(8) == 0 and bool(wait(lambda: find(ED)))); check('포커스 유지', U.GetForegroundWindow() != e.h)
    print('잘린 글자:', sorted(set(e.cut))[:12])
try:
    main()
    U.PostMessageW(find(CT, False), 0x10, 0, 0); time.sleep(.3); e = find(ED)
    if app.poll() is None and e: v = View(ED); v.has('변경한 내용') and v.click('d:b1')
    check('정상 종료', wait(lambda: app.poll() is not None) is not None)
    # 재시작, 손상 파일, 새 형식
    app = start(); e = View(ED); check('재시작 후 도움말 자동 표시 없음', not e.has('1. 자리 만들기')); check('재시작 후 레이아웃', e.has('저장됨')); check('재시작 후 복원 없음', 'restore' not in e.H)
    # 후보가 여러 개: 편집 창에서는 선택 대화 상자, 단축키에서는 빠른 배치
    hs = finds_kid(); old = [vis(h) for h in hs]
    e.click('apply'); check('창 선택 요청', e.has('배치할 창을 선택하세요')); m = e.ids('d:m'); check('후보 표시', len(m) >= 5, m); e.click('d:dim', .02, .5); check('바깥 눌러 창 고르기 취소', 'd:bg' not in e.load().H); e.click('apply'); m = e.ids('d:m'); e.click(m[0]); e.shot('20-match')
    check('고르기 전 이동 없음', [vis(h) for h in hs] == old); e.click('d:b0'); time.sleep(.1); check('고른 창만 이동', sum(a != b for a, b in zip(old, [vis(h) for h in hs])) == 1); e.click('restore'); time.sleep(.1); check('선택 후 복원', [vis(h) for h in hs] == old)
    app.kill(); app.wait(); app = start(); e = View(ED); hot(1); q = View(QK); check('단축키는 빠른 배치로 선택', q.has('창을 고르세요')); q.shot('21-need'); q.key(27); check('취소 시 이동 없음', [vis(h) for h in hs] == old); app.kill(); app.wait()
    # 대화 상자를 연 채 다른 레이아웃을 적용해도 처음 물은 레이아웃만 바뀜
    kept = open(DATA, encoding='utf-8').read(); app = start(); e = View(ED); names = lambda: [l['name'] for l in data()['layouts']]
    def tray(i): U.PostMessageW(find(CT, False), 0x8001, 0, 0x7B); wait(lambda: find(MN)); menu(i); time.sleep(.1)
    e.click('layouts'); menu(-2); e.type('d:name', '겹침 시험'); two = names(); check('두 번째 레이아웃', len(two) > 1 and two[-1] == '겹침 시험', two)
    e.click('layouts'); menu(-1); check('삭제 확인 창', e.has('‘겹침 시험’ 레이아웃을 삭제할까요'))
    tray(2); check('트레이 적용보다 답이 먼저', e.has('‘겹침 시험’ 레이아웃을 삭제할까요') and not find(QK)); tray(1); check('트레이 빠른 배치보다 답이 먼저', not find(QK) and 'd:bg' in e.load().H)
    e.click('d:b0'); check('물은 레이아웃만 삭제', names() == two[:-1], names())
    e.click('layouts'); menu(-2); e.type('d:name', '겹침 시험'); e.click('settings'); tray(2); check('안내용 대화 상자는 닫고 실행', 'd:bg' not in e.load().H and bool(find(QK))); q = View(QK)
    e.click('layouts'); menu(-4); check('빠른 배치 중 이름 창', e.has('레이아웃 이름 바꾸기')); q_ids = lambda c: [k for k in q.ids(c) if k[1:].isdigit()]; n0 = names(); q.click(q_ids('l')[-1])
    q.click(q_ids('w')[0]); q.click(q_ids('m')[0]); q.click('ok'); time.sleep(.2); check('다른 레이아웃을 불러오면 이름 창 취소', not e.has('레이아웃 이름 바꾸기') and names() == n0 and e.has('겹침 시험'), e.T)
    hot(2); time.sleep(.1); check('시험 창 위치 복원', [vis(h) for h in hs] == old); app.kill(); app.wait(); open(DATA, 'w', encoding='utf-8').write(kept)
    # 배치 계획에서 우클릭: 영역 비우기, 영역 삭제
    app = start(); e = View(ED); right = lambda p: (e.mouse(0x204, p, 2), e.mouse(0x205, p), time.sleep(.05))
    k = len(e.ids('sel')); w = [x for x in e.ids('w') if x[1:].isdigit()][0]; a = e.ids('ar')[-1]; e.drag(e.pt(w, .3), e.pt(a, .5, .3)); right(e.pt(a, .5, .3)); m = View(MN); check('우클릭 메뉴', m.has('영역 비우기') and m.has('영역 삭제'), m.T); m.shot('30-right-menu'); e.shot('30-right')
    menu(-2); check('우클릭 비우기', e.has('비어 있음') and not e.has('다른 창, ') and len(e.ids('sel')) == k and any(x.startswith('p' + w[1:]) for x in e.H) and sum(t == '넣기' for t in e.T) == 5, e.T); right(e.pt(a, .5, .3)); menu(-1); check('우클릭 삭제', len(e.ids('sel')) == k - 1 and a not in e.load().H, (k, a, e.ids('sel'), e.ids('ar'))); e.click('s:back'); check('삭제 되돌리기', len(e.ids('sel')) == k)
    i = [x for x in e.load().H if x.startswith('ka:')]; check('영역 단축키 칸', len(i) == 1, i); n1 = len(e.ids('sel')); f = e.H['apply']; e.mouse(0x201, (f[0] - 4, f[1] + 18), 1); e.mouse(0x202, (f[0] - 4, f[1] + 18)); check('가려진 칸은 반응 없음', not e.has('새 단축키를 누르세요') and len(e.ids('sel')) == n1); wheel(e, -1200); e.click(i[0]); check('영역 단축키 대기', e.has('새 단축키를 누르세요')); right(e.pt(a, .5, .3)); check('우클릭하면 입력 대기 종료', not e.has('새 단축키를 누르세요')); View(MN).key(27)
    r = e.load().H['canvas']; right((r[0] + 5, r[1] + 5)); check('빈 곳은 메뉴 없음', not find(MN)); p = e.pt(e.ids('ar')[0]); e.click('settings'); right(p); check('대화 상자 중 메뉴 없음', not find(MN)); app.kill(); app.wait()
    # 프로그램 하나만 빼기: 영역 우클릭, 열린 창 목록의 버튼
    app = start(); e = View(ED); ws = [x for x in e.ids('w') if x[1:].isdigit()][:2]; xs = ['wx' + x[1:] for x in ws]; a = e.ids('ar')[-1]; check('안 넣은 창은 빼기 버튼 없음', not e.ids('wx')); e.drag(e.pt(ws[0], .3), e.pt(a, .5, .3)); e.drag(e.pt(ws[1], .3), e.pt(a, .5, .3)); menu(0); check('넣은 창에 빼기 버튼', sorted(e.ids('wx')) == sorted(xs), e.ids('wx'))
    right(e.pt(a, .5, .3)); m = View(MN); ns = m.T[1:m.T.index('영역 비우기')]; on = [t for t in ns if not t.endswith(' 자리')]; check('우클릭 메뉴에 넣은 창', m.T[0].endswith('에서 빼기') and len(on) == 2, m.T); m.shot('31-remove-menu'); e.shot('31-remove-list'); menu(ns.index(on[0])); check('고른 창만 빼기', e.has(f'‘{on[0]}’ 창을 영역') and len(e.ids('wx')) == 1, e.T)
    right(e.pt(a, .5, .3)); m = View(MN); check('나머지 창은 유지', on[0] not in m.T and on[1] in m.T, m.T); m.key(27); e.click('s:back'); check('우클릭 빼기 되돌리기', len(e.ids('wx')) == 2)
    e.click(xs[0]); check('목록에서 빼기', e.ids('wx') == [xs[1]] and e.has('에서 뺐습니다') and bool(U.IsWindow(W.HWND(int(ws[0][1:])))), e.T); e.shot('32-removed'); e.click('s:back'); check('목록 빼기 되돌리기', len(e.ids('wx')) == 2)
    e.click('p' + ws[0][1:]); menu(-1); check('최소화 칸으로 옮기기', len(e.ids('mc')) == 1 and xs[0] in e.H); e.click(xs[0]); check('최소화 칸도 목록에서 빼기', not e.ids('mc') and e.ids('wx') == [xs[1]] and e.has('최소화 칸에서 뺐습니다'), e.T); app.kill(); app.wait()
    # 칸 경계를 끌어 너비 조절, 최소 너비, 다시 실행해도 유지
    app = start(); e = View(ED); W3 = lambda: (e.load().H['zl'][0] + 2, e.H['canvas'][2], 1264 - e.H['zr'][0] - 6); pull = lambda i, d: (lambda p: e.drag(p, (p[0] + d, p[1])))(e.pt(i, .5, .7))
    l0, c0, a0 = W3(); pull('zl', 60); pull('zr', -50); l1, c1, a1 = W3(); check('칸 너비 조절', abs(l1 - l0 - 60) <= 1 and abs(a1 - a0 - 50) <= 1 and c1 < c0 - 100, (l0, a0, l1, a1)); e.shot('31-wide')
    e.drag(e.pt('zl', .5, .7), (900, 500), drop=False); e.shot('32-divider'); e.mouse(0x202, (900, 500)); check('배치 계획 최소 너비', W3()[1] >= 339, W3()); pull('zl', -900); pull('zr', 900); l2, c2, a2 = W3(); check('칸 최소 너비', (l2, a2) == (230, 296), (l2, a2)); e.shot('33-narrow')
    pull('zl', 70); pull('zr', -44); w1 = W3(); app.kill(); app.wait(); check('너비 저장', data()['settings']['listWidth'] == 300 and data()['settings']['areaWidth'] == 340, data()['settings']); app = start(); e = View(ED); check('다시 실행해도 유지', W3() == w1, (W3(), w1))
    U.SetWindowPos(e.h, 0, 0, 0, 940, 560, 0x16); time.sleep(.1); check('좁은 창에서 겹치지 않음', e.load().H['canvas'][2] >= 320, e.H['canvas']); e.shot('34-small'); app.kill(); app.wait()
    # 영역보다 큰 창: 배치 전 안내, 맞추기, 배치 결과에서 맞추기
    d = data(); keep = open(DATA, encoding='utf-8').read(); l = d['layouts'][0]; d['layouts'] = [l]; ws = l['areas'][0]
    l['areas'] = [{**ws, 'letter': 'A', 'rect': [0, 0, 400, 300], 'windows': []}, {**ws, 'letter': 'B', 'rect': [400, 0, 600, 900], 'windows': []}]
    json.dump(d, open(DATA, 'w', encoding='utf-8'), ensure_ascii=False); app = start(); e = View(ED); e.type('find', '최소', False); w = [k for k in e.ids('w') if k[1:].isdigit()][0]; mh = int(w[1:])
    e.click('p' + w[1:]); menu(0); e.click(e.ids('sel')[0]); check('배치 전 안내', e.has('더 작아지지 않아') and e.has('최소 ') and 'grow' in e.H, e.T); e.shot('24-too-small')
    hot(4); q = View(QK); check('빠른 배치 안내', q.has('최소 ') or q.has('!')); q.shot('25-quick-small'); q.key(27)
    e.click('grow'); check('맞추기와 옆 영역', e.has('크기를 6') and e.has('옆 영역 B') and 'grow' not in e.H, e.T); e.shot('26-fitted'); e.click('s:back'); check('맞추기 되돌리기', 'grow' in e.load().H)
    e.click('apply'); time.sleep(.1); check('배치 결과', e.has('1개는 영역보다 큽니다')); e.click('s:notes'); e.click('d:dim', .02, .5); check('바깥 눌러 결과 닫기', 'd:bg' not in e.load().H); e.click('s:notes'); check('결과에서 맞추기', e.has('영역을 창 크기에 맞추기')); e.shot('27-notes'); e.click('d:b1'); check('결과에서 맞춤', 'grow' not in e.load().H and e.has('크기를 6'), e.T)
    # 창의 최소 크기보다 작게 줄이지 못함: 끌기, 수치, 비율
    a = e.ids('ar')[-1]; r = e.load().H[a]; p = e.pt('h10'); e.drag(p, (p[0] - 60, p[1] - 40), drop=False); check('끌어서 줄이기 막음', e.load().H[a] == r and e.has('더 줄일 수 없습니다'), e.H[a]); e.shot('28-limit'); e.mouse(0x202, (p[0] - 60, p[1] - 40)); check('놓으면 안내 사라짐', not e.has('더 줄일 수 없습니다'))
    e.drag(p, (p[0] + 40, p[1] + 30)); check('늘리기는 가능', e.load().H[a][2] > r[2] + 20); p = e.pt('h10'); e.drag(p, (p[0] - 90, p[1] - 90)); check('최소 크기까지만 줄어듦', e.load().H[a][2:] == r[2:], (r, e.H[a]))
    e.type('f2', '300'); check('수치 입력 막음', e.has('픽셀보다 작아지지 않아') and '686' in e.T, e.T); e.click('rh0'); check('비율 버튼 막음', '493' in e.load().T, e.T); e.shot('29-field-limit')
    r1 = vis(mh); e.click('apply'); time.sleep(.1); check('맞춘 뒤 그대로 배치', vis(mh) == r1 and not e.has('영역보다')); e.click('restore'); time.sleep(.05)
    while 'restore' in e.load().H and vis(mh) != old[hs.index(mh)]: e.click('restore'); time.sleep(.05)
    app.kill(); app.wait(); open(DATA, 'w', encoding='utf-8').write(keep)
    # 창을 빈 곳에 끌어 놓으면 지금 크기로 영역 추가
    app = start(); e = View(ED); wk = [k for k in e.ids('w') if k[1:].isdigit()]; k = next(k for k in wk if int(k[1:]) == mh); n0 = len(e.ids('ar')); cx, cy, cw, chh = e.load().H['canvas']; v = vis(mh); sz = f'{v[2] - v[0]} × {v[3] - v[1]}'
    p = (cx + 30, cy + chh // 2 + 40); e.drag(e.pt(k, .3), p, drop=False); check('놓기 전 크기 표시', e.has(sz) and len(e.ids('ar')) == n0, (sz, e.T)); e.shot('38-drop-preview')
    e.mouse(0x202, p); time.sleep(.05); check('놓으면 영역 추가', len(e.ids('ar')) == n0 + 1 and e.has('만들고') and str(v[2] - v[0]) in e.T and str(v[3] - v[1]) in e.T, e.T); e.shot('39-dropped')
    e.click('s:back'); check('추가 되돌리기', len(e.ids('ar')) == n0 and not e.has('만들고'))
    e.drag(e.pt(k, .3), p, drop=False); send(e.h, 0x100, 27); e.mouse(0x202, p); check('Esc로 취소', len(e.ids('ar')) == n0 and not e.has(sz), e.T)
    e.drag(e.pt(k, .3), (cx - 60, cy + 200)); check('배치 계획 밖은 무시', len(e.ids('ar')) == n0)
    e.drag(e.pt(k, .3), e.pt(e.ids('ar')[-1], .5, .5)); check('영역 위에서는 그 영역에 넣기', len(e.ids('ar')) == n0 and e.has('dd 최소 크기'))
    e.drag(e.pt(k, .3), p); check('넣은 창도 새 영역으로', len(e.ids('ar')) == n0 + 1); app.kill(); app.wait(); open(DATA, 'w', encoding='utf-8').write(keep)
    # 끄는 영역은 맨 앞에 표시하고, 놓으면 원래 앞뒤 순서 유지
    app = start(); e = View(ED); o0 = e.ids('ar'); back = o0[0]; bx, by, bw, bh = e.H[back]; f = next(i for i in o0[1:] if e.H[i][0] < bx + bw and bx < e.H[i][0] + e.H[i][2]); fx, fy, fw, fh = e.H[f]
    p = next((x, y) for y in range(by + bh - 14, by, -6) for x in range(bx + bw - 14, bx, -6) if not (fx - 9 < x < fx + fw + 9 and fy - 9 < y < fy + fh + 9)); to = (p[0] - 60, p[1] - 20)
    e.drag(p, to, drop=False); check('끄는 영역이 맨 앞', e.ids('ar')[-1] == back and sorted(e.ids('ar')) == sorted(o0), (o0, e.ids('ar'))); e.shot('43-drag-top'); e.mouse(0x202, to); check('놓으면 원래 순서', e.ids('ar') == o0 and e.H[back][0] < bx, (o0, e.ids('ar')))
    app.kill(); app.wait(); open(DATA, 'w', encoding='utf-8').write(keep)
    # 앱 아이콘은 영역 크기와 관계없이 정가운데. 흰 바탕의 좌우·위아래 여백을 비교
    d = json.loads(keep); l = d['layouts'][d['current']]; ws = {**l['areas'][0]};
    for k, (aw, ah) in enumerate(((640, 720), (1000, 900), (2000, 1200), (686, 400))):
        l['areas'] = [{**ws, 'letter': 'A', 'rect': [100, 100, aw, ah], 'windows': []}]; json.dump(d, open(DATA, 'w', encoding='utf-8'), ensure_ascii=False); app = start(); e = View(ED); e.click('p' + w[1:]); menu(0); e.shot(f'44-icon-{k}')
        q = e.load().H[e.ids('ar')[0]]; im = Image.open(os.path.join(OUT, f'44-icon-{k}.png')); rc, pt = W.RECT(), W.POINT(); U.GetWindowRect(e.h, C.byref(rc)); U.ClientToScreen(e.h, C.byref(pt)); ox, oy = pt.x - rc.left + q[0], pt.y - rc.top + q[1]
        col = im.getpixel((ox + q[2] // 2, oy + q[3] - 12)); cx, cy = ox + q[2] // 2, oy + q[3] // 2
        def run(dx, dy, x=cx, y=cy):  # 가운데에서 바깥으로 가며 영역 색이 나올 때까지의 거리
            for s in range(1, 60):
                if sum(abs(a - b) for a, b in zip(im.getpixel((x + dx * s, y + dy * s)), col)) < 40: return s
            return 99
        r4 = [run(-1, 0), run(1, 0), run(0, -1), run(0, 1)]; check(f'아이콘 정가운데 {aw}×{ah}', abs(r4[0] - r4[1]) <= 2 and abs(r4[2] - r4[3]) <= 4 and 9 < r4[0] < 30, r4); app.kill(); app.wait()
    open(DATA, 'w', encoding='utf-8').write(keep)
    # 최소화 칸: 끌어 놓기, 메뉴로 넣기, 옮기기, 빼기, 적용, 되돌리기, 저장
    d = json.loads(keep); l = d['layouts'][d['current']]; l.pop('minimized', None); l['areas'] = [{**l['areas'][0], 'letter': 'A', 'rect': [100, 100, 1200, 900], 'windows': []}]; json.dump(d, open(DATA, 'w', encoding='utf-8'), ensure_ascii=False); app = start(); e = View(ED)
    ws = [k for k in e.ids('w') if k[1:].isdigit()]; hs3 = [int(k[1:]) for k in ws[:3]]; old3 = [vis(h) for h in hs3]; check('최소화 칸 안내', e.has('여기로 끌어다 놓으세요') or e.has('여기에 놓으세요')); e.shot('45-min-empty')
    p, q = e.pt(ws[0], .3), e.pt('min', .6); e.drag(p, q, drop=False); e.shot('46-min-drop'); e.mouse(0x202, q); check('끌어 넣기', len(e.ids('mc')) == 1 and e.has('최소화할 창') and len(e.ids('ar')) == 1)
    e.click('p' + ws[1][1:]); View(MN).shot('47-min-menu'); menu(1); check('메뉴로 넣기', len(e.ids('mc')) == 2 and len(e.ids('sm')) == 2); e.click('free1'); check('배치 안 한 창에서 제외', ws[0] not in e.ids('w') and ws[2] in e.H); e.click('free0'); e.click('p' + ws[2][1:]); menu(0); e.click('min', .02); e.shot('48-min-filled')
    e.click('apply'); check('최소화 적용', wait(lambda: [bool(U.IsIconic(h)) for h in hs3] == [True, True, False]) and e.has('1개를 배치하고 2개를 최소화했습니다'), e.T); e.shot('49-min-applied')
    e.click('s:undo'); check('최소화 되돌리기', wait(lambda: [vis(h) for h in hs3] == old3 and not any(U.IsIconic(h) for h in hs3)), ([vis(h) for h in hs3], old3))
    e.click('save'); s3 = data()['layouts'][data()['current']]; check('최소화 칸 저장', len(s3['minimized']) == 2 and 'dd ' not in open(DATA, encoding='utf-8').read(), s3)
    c = e.ids('mc'); e.drag(e.pt(c[0], .4), e.pt('ar' + e.ids('ar')[0][2:], .5, .3)); m = find(MN); menu(0) if m else None; check('영역으로 옮기기', len(e.ids('mc')) == 1 and not e.has('저장됨')); e.click(e.ids('mx')[0]); check('칸에서 빼기', not e.ids('mc')); e.click('s:back'); check('빼기 되돌리기', len(e.ids('mc')) == 1)
    e.click('min', .02); e.click(e.ids('sm')[0]); View(MN).shot('50-min-slot-menu'); menu(2); check('제목 조건', e.has('제목에 들어 있는 단어')); e.type(e.ids('sk')[0], '최소'); e.shot('51-min-cond'); e.click('addwin'); check('창 추가 화면', e.has('최소화 칸에 넣을 창')); e.shot('52-min-pick'); e.key(27); e.click('reset'); check('초기화', not e.ids('mc') and 'reset' not in e.H, e.ids('mc')); app.kill(); app.wait()
    # 저장한 최소화 칸의 자동 연결. 맞는 창이 하나면 바로, 여러 개면 고르기
    l['minimized'] = [{'program': 'win_tests.exe', 'keyword': '최소', 'auto': True}]; l['areas'] = []; json.dump(d, open(DATA, 'w', encoding='utf-8'), ensure_ascii=False); app = start(); e = View(ED); check('자리 표시', len(e.ids('mc')) == 1 and e.has('자리')); e.click('apply'); check('자동 연결 후 최소화', e.has('창 1개를 최소화했습니다'), e.T); e.click('s:undo'); app.kill(); app.wait()
    l['minimized'][0]['keyword'] = ''; json.dump(d, open(DATA, 'w', encoding='utf-8'), ensure_ascii=False); app = start(); e = View(ED); e.click('apply'); check('여러 개면 고르기', e.has('배치할 창을 선택하세요') and e.has('최소화할 ') and not any(U.IsIconic(h) for h in hs3)); e.shot('53-min-match')
    mm = e.ids('d:m'); check('여러 개 선택 안내', e.has('여러 개 선택 가능') and not e.ids('d:e'), e.T); [e.click(k) for k in (mm[0], mm[1], mm[2], mm[2])]; check('여러 개 선택', e.has('2개 선택, 자리 1개 추가'), e.T); e.shot('53-min-match-many'); e.click('d:b0'); check('고른 창 모두 최소화', wait(lambda: sum(bool(U.IsIconic(int(k[1:]))) for k in ws) == 2) and e.has('창 2개를 최소화했습니다') and len(e.ids('mc')) == 2 and 'save' in e.H, e.T)
    e.click('s:undo'); check('고른 창 되돌리기', wait(lambda: not any(U.IsIconic(int(k[1:])) for k in ws))); e.click('save'); check('추가한 자리 저장', len(data()['layouts'][data()['current']]['minimized']) == 2); app.kill(); app.wait(); json.dump(d, open(DATA, 'w', encoding='utf-8'), ensure_ascii=False); app = start(); e = View(ED); hot(1); q = wait(lambda: find(QK)); check('단축키는 빠른 배치로 고르기', bool(q));
    if q: q = View(QK); q.shot('54-min-quick'); q.key(0xBD); check('키로 최소화 넣기', q.has('창 1개 배치')); q.shot('55-min-quick-set'); q.click([k for k in q.ids('o') if k[1:].isdigit()][0]); check('빼기', not q.has('창 1개 배치')); q.click('cmin'); q.click('ok'); check('빠른 배치로 최소화', wait(lambda: sum(bool(U.IsIconic(int(k[1:]))) for k in ws) == 1)); hot(2)
    app.kill(); app.wait(); [U.ShowWindow(W.HWND(int(k[1:])), 4) for k in ws if U.IsIconic(int(k[1:]))]
    d = json.loads(keep); l = d['layouts'][d['current']]; l['minimized'] = [{'program': f'long-program-name-{i}.exe', 'keyword': '', 'auto': True} for i in range(8)]; json.dump(d, open(DATA, 'w', encoding='utf-8'), ensure_ascii=False); app = start(); e = View(ED); U.SetWindowPos(W.HWND(e.h), None, 0, 0, 940, 620, 0x16); time.sleep(.2); check('넘치는 창은 개수로 표시', 0 < len(e.ids('mc')) < 8 and any(t.startswith('외 ') for t in e.T), e.ids('mc')); e.shot('56-min-many'); app.kill(); app.wait(); open(DATA, 'w', encoding='utf-8').write(keep)
    # 모니터 닉네임: 이름 클릭, 우클릭, 설정, 중복 거절, 다시 실행, 원래 이름
    app = start(); e = View(ED); ms = e.ids('mon:'); base = [l['name'] for l in json.loads(keep)['layouts'][json.loads(keep)['current']]['monitors']]; check('모니터 이름 영역', len(ms) >= 1, ms); saved0 = e.has('저장됨')
    e.click(ms[0]); check('이름 입력 창', e.has('모니터 이름 바꾸기')); e.shot('57-nick-dialog'); e.type('d:name', '  왼쪽 큰 화면 '); check('닉네임 표시', e.has('왼쪽 큰 화면') and not e.has('모니터 이름 바꾸기') and e.has('저장됨') == saved0, e.T); check('닉네임 저장', data()['settings']['monitorNames'] == [{'id': ms[0][4:], 'name': '왼쪽 큰 화면'}] and all(m['name'] in base for l in data()['layouts'] for m in l['monitors'] if m['id'] == ms[0][4:]), data()['settings']); e.shot('58-nick')
    if len(ms) > 1:
        e.click(ms[1]); e.type('d:name', '왼쪽 큰 화면'); check('중복 이름 거절', e.has('다른 모니터에서 쓰고 있는 이름')); e.shot('59-nick-same'); e.key(27); e.key(27)
        e.click('settings'); e.click('d:t3'); check('설정에서 표시', e.has('비워 두면 원래 이름')); e.shot('60-nick-settings'); e.type('d:mn' + ms[1][4:], '왼쪽 큰 화면'); check('설정에서도 중복 거절', e.has('다른 모니터에서 쓰고 있는 이름')); e.shot('61-nick-settings-err'); e.type('d:mn' + ms[1][4:], '세로'); check('설정에서 변경', len(data()['settings']['monitorNames']) == 2 and not e.has('쓰고 있는 이름')); e.click('d:done')
    app.kill(); app.wait(); app = start(); e = View(ED); check('다시 실행해도 닉네임 유지', e.has('왼쪽 큰 화면')); hot(4); q = View(QK); check('빠른 배치에도 닉네임', q.has('왼쪽 큰 화면') or q.has('세로'), q.T); hot(4)
    r = e.load().H[ms[0]]; right((r[0] + r[2] // 2, r[1] + r[3] // 2)); View(MN).shot('62-nick-menu'); menu(1); check('원래 이름으로', not e.has('왼쪽 큰 화면') and all(n['id'] != ms[0][4:] for n in data()['settings'].get('monitorNames', []))); e.click(ms[0]); e.type('d:name', '가' * 40); check('긴 이름 제한', max(len(n['name']) for n in data()['settings']['monitorNames']) == 30); U.SetWindowPos(W.HWND(e.h), None, 0, 0, 940, 620, 0x16); time.sleep(.2); e.shot('63-nick-long'); app.kill(); app.wait(); open(DATA, 'w', encoding='utf-8').write(keep)
    # 레이아웃 아이콘: 이모지 고르기, 직접 입력, 메뉴, 빠른 배치, 다시 실행, 배치 그림으로 복귀
    app = start(); e = View(ED); cur = lambda: data()['layouts'][data()['current']].get('icon'); saved0 = e.has('저장됨'); wide = e.H['licon'][2]
    e.click('licon'); check('아이콘 선택 창', e.has('레이아웃 아이콘') and len(e.ids('d:em')) == 73, e.ids('d:em')); e.shot('77-icon-dialog'); e.click('d:em4'); check('이모지 지정', cur() == '📅' and e.has('📅') and not e.has('레이아웃 아이콘') and e.has('저장됨') == saved0, cur()); check('그림 자리 너비', e.H['licon'][2] < wide and e.H['licon'][0] + e.H['licon'][2] <= e.H['layouts'][0]); e.shot('78-icon')
    e.click('layouts'); View(MN).shot('79-icon-menu'); check('메뉴에도 이모지', View(MN).has('📅')); menu(len(data()['layouts']) + 2); check('메뉴에서 열기', e.has('레이아웃 아이콘')); e.shot('80-icon-selected')
    e.type('d:emoji', 'abc'); check('이모지가 아니면 거절', e.has('이모지를 하나만') and cur() == '📅'); e.shot('81-icon-err'); e.type('d:emoji', '🦊📅'); check('두 개는 거절', e.has('이모지를 하나만') and cur() == '📅'); e.type('d:emoji', ' 🦊 '); check('직접 입력', cur() == '🦊' and not e.has('레이아웃 아이콘'), cur())
    e.click('licon'); e.key(0x28); e.key(0x27); e.key(0x28); e.key(13); check('방향키로 선택', cur() == '🖥️', cur()); e.click('licon'); e.type('d:emoji', '🐱', False); e.click('d:emok'); check('지정 버튼', cur() == '🐱', cur())
    app.kill(); app.wait(); app = start(); e = View(ED); check('다시 실행해도 아이콘 유지', e.has('🐱')); hot(4); q = View(QK); check('빠른 배치에도 아이콘', q.has('🐱')); q.shot('82-icon-quick'); hot(4)
    U.SetWindowPos(W.HWND(e.h), None, 0, 0, 940, 560, 0x16); time.sleep(.1); e.click('licon'); e.shot('83-icon-small'); b = e.load().H; check('작은 창에서도 모두 표시', b['d:b0'][1] > b['d:emoji'][1] + b['d:emoji'][3] and b['d:em71'][1] + b['d:em71'][3] <= b['d:emoji'][1]); e.key(27); check('Esc는 그대로', cur() == '🐱')
    e.click('licon'); e.click('d:thumb'); check('배치 그림으로 복귀', cur() is None and not e.has('🐱') and e.H['licon'][2] == wide); app.kill(); app.wait(); open(DATA, 'w', encoding='utf-8').write(keep)
    # 넣은 프로그램만 한 번에 비우기
    app = start(); e = View(ED); e.type('find', '최소', False); e.click('p' + w[1:]); menu(0); a0 = {i: e.H[i][2:] for i in e.ids('ar')}; pos = vis(mh); check('초기화 전', e.has('win_tests 자리') and e.has('초기화') and 'reset' in e.H); e.shot('40-before-reset')
    e.click('reset'); e.load(); check('초기화', {i: e.H[i][2:] for i in e.ids('ar')} == a0 and e.has('모두 비웠습니다') and not e.has('win_tests 자리') and 'reset' not in e.H and vis(mh) == pos, e.T); e.shot('41-reset')
    e.click('s:back'); check('초기화 되돌리기', e.has('자리') and 'reset' in e.H and e.has('dd 최소 크기')); U.SetWindowPos(e.h, None, 0, 0, 940, 560, 0x16); time.sleep(.05); e.shot('42-reset-small')
    app.kill(); app.wait(); open(DATA, 'w', encoding='utf-8').write(keep)
    # 관리자 권한 창 안내에서 바로 전환. 권한 확인 창 대신 일반 실행으로 대체
    ENV.update(DD_TEST_LOCKED=str(mh), DD_TEST_VERB='no-such-verb'); app = start(); e = View(ED); e.type('find', '최소', False); e.click('p' + w[1:]); menu(0); e.click(e.ids('sel')[-1]) if not e.has('관리자 권한으로 실행 중') else None
    check('관리자 안내 버튼', e.has('관리자 권한으로 실행 중') and 'elevate' in e.H and 'grow' not in e.H, e.T); e.shot('35-elevate'); was = e.load().T
    U.SetWindowPos(e.h, None, 0, 0, 940, 560, 0x16); time.sleep(.05); check('좁은 창의 버튼', e.has('권한 전환'), e.T); e.shot('36-elevate-small')
    e.click('elevate'); t = wait(lambda: find(TS)); check('실행 실패 안내', t and View(TS, t).has('실행하지 못했습니다') and app.poll() is None and not os.path.exists(os.path.join(DIR, 'session.json')))
    app.kill(); app.wait(); ENV['DD_TEST_VERB'] = ''; app = start(); e = View(ED); e.type('find', '최소', False); e.click('p' + w[1:]); menu(0); e.click(e.ids('sel')[-1]) if not e.has('관리자 권한으로 실행 중') else None; check('전환할 수 없으면 버튼 없음', e.has('관리자 권한으로 실행 중') and 'elevate' not in e.H)
    app.kill(); app.wait(); ENV['DD_TEST_VERB'] = 'open'; app = start(); e = View(ED); e.type('find', '최소', False); e.click('p' + w[1:]); menu(0); e.click(e.ids('sel')[-1]) if not e.has('관리자 권한으로 실행 중') else None; areas = len(e.ids('ar')); saved = open(DATA, encoding='utf-8').read()
    e.click('elevate'); check('기존 앱 종료', wait(lambda: app.poll() is not None)); h = wait(lambda: U.FindWindowW(ED, None) if U.IsWindowVisible(U.FindWindowW(ED, None)) else None); check('다시 실행됨', bool(h))
    app = Other(h); e = View(ED); check('이어받기', len(e.ids('ar')) == areas and not e.has('관리자 권한으로 실행 중') and e.has('dd 최소 크기') and not e.has('저장됨'), e.T); check('임시 파일 정리', not os.path.exists(os.path.join(DIR, 'session.json')) and open(DATA, encoding='utf-8').read() == saved); e.shot('37-elevated')
    x = start(); check('두 번 실행되지 않음', wait(lambda: x.poll() is not None) and app.poll() is None)
    send(find(CT, False), 0x10); check('저장 확인 후 종료 요청', wait(lambda: e.has('변경한 내용을 저장할까요'))); app.kill(); app.wait(); [ENV.pop(k) for k in ('DD_TEST_LOCKED', 'DD_TEST_VERB')]; open(DATA, 'w', encoding='utf-8').write(keep)
    # Windows 종료: 저장하지 않은 변경이 있을 때만 막고 저장 여부를 물음
    app = start(); e = View(ED); ct = find(CT, False); end = lambda how=0: send(ct, 0x11, 0, how); why = lambda: U.ShutdownBlockReasonQuery(W.HWND(e.h), None, C.byref(W.DWORD(0)))
    check('변경이 없으면 종료 허용', end() == 1 and 'd:bg' not in e.load().H and not why())
    e.click(e.ids('sel')[0]); e.click('amore'); menu(-1); k = len(e.ids('sel')); check('저장하지 않은 변경', 'save' in e.load().H); check('강제 종료는 허용', end(0x40000000) == 1 and 'd:bg' not in e.load().H)
    e.click('w:x'); check('숨김', not find(ED)); check('종료를 막고 저장 확인', end() == 0 and bool(find(ED)) and e.has('변경한 내용을 저장할까요') and bool(why())); check('다시 요청해도 유지', end() == 0 and e.has('변경한 내용을 저장할까요')); e.shot('77-shutdown')
    e.click('d:b2'); check('취소하면 편집 유지', app.poll() is None and len(e.ids('sel')) == k and 'save' in e.load().H); end(); e.click('d:b0'); check('저장 후 종료', wait(lambda: app.poll() is not None) is not None); app = start(); e = View(ED); check('종료 때 저장한 내용', len(e.ids('sel')) == k and 'save' not in e.H, (k, e.ids('sel'))); app.kill(); app.wait(); open(DATA, 'w', encoding='utf-8').write(keep)
    # 단축키 입력을 시작하지 못하면 바로 취소하고 기존 단축키를 다시 등록
    hk = data()['settings']['hotkeys']['apply']; own = lambda: not U.RegisterHotKey(None, 701, hk['mods'], hk['vk']) or not U.UnregisterHotKey(None, 701)
    app = start(); e = View(ED); e.click('settings'); check('기존 단축키 등록', own()); e.click('kc:0'); check('입력 중에는 해제', e.has('새 단축키를 누르세요') and not own()); e.key(27); app.kill(); app.wait()
    ENV['DD_TEST_NOHOOK'] = '1'; app = start(); e = View(ED); e.click('settings'); e.click('kc:0'); t = wait(lambda: find(TS)); check('입력 시작 실패 안내', bool(t) and View(TS, t).has('단축키 입력을 시작하지 못했습니다')); check('입력 대기 없이 단축키 유지', not e.has('새 단축키를 누르세요') and own() and data()['settings']['hotkeys']['apply'] == hk); e.shot('78-capture-fail'); app.kill(); app.wait(); del ENV['DD_TEST_NOHOOK']
    # 연결되지 않은 모니터의 영역
    d = data(); keep = open(DATA, encoding='utf-8').read()
    for l in d['layouts']:
        for x in l['areas']: x['monitor'] = 'GONE'
        for x in l['monitors'][:1]: x['id'], x['name'] = 'GONE', '회사 모니터'
    json.dump(d, open(DATA, 'w', encoding='utf-8'), ensure_ascii=False); app = start(); e = View(ED); check('분리 안내', e.has('연결되어 있지 않습니다')); e.shot('22-missing')
    a = e.ids('ar')[-1]; r = e.load().H[a]; p = e.pt(a, .5, .6); e.drag(p, (p[0], p[1] + 30)); r2 = e.load().H[a]; check('분리 모니터 영역 이동', r2[0] == r[0] and 0 <= r2[1] - r[1] <= 31, (r, r2)); e.click('layouts'); menu(0)
    if e.has('변경한 내용을 저장할까요'): e.click('d:b1')
    e.click('apply'); check('건너뛴 이유', e.has('배치하지 못') or e.has('연결') ); check('분리 시 이동 없음', [vis(h) for h in hs] == old); e.shot('23-skipped'); app.kill(); app.wait(); open(DATA, 'w', encoding='utf-8').write(keep)
    good = open(DATA, encoding='utf-8').read(); open(DATA, 'w').write('{broken'); app = start(); t = View(TS); check('손상 안내', t.has('손상')); check('손상 파일 보관', any(f.endswith('.bak') for f in os.listdir(DIR))); app.kill(); app.wait()
    open(DATA, 'w', encoding='utf-8').write('{"version": 9}'); app = start(); t = View(TS); check('새 형식 안내', t.has('더 새로운 버전')); View(ED).click('settings'); v = View(ED); v.click('kxc:0'); check('새 형식 보존', open(DATA).read() == '{"version": 9}'); app.kill(); app.wait()
    os.remove(DATA); app = start(); e = View(ED); check('설정 파일이 없으면 도움말', e.has('1. 자리 만들기')); e.click('d:done'); k = [k for k in e.ids('w') if k[1:].isdigit()][0]; e.drag(e.pt(k, .3), e.pt('canvas', .4, .45)); check('첫 화면에서 끌어 추가', len(e.ids('ar')) == 1 and e.has('영역 A') and e.has('만들고'), e.T); app.kill(); app.wait()
    app = start('--tray'); time.sleep(.5); check('트레이로 시작', app.poll() is None and not find(ED))
finally:
    for p in (app, kid):
        if p.poll() is None: p.kill()
    shutil.rmtree(DIR, ignore_errors=True); noreg()
print(f'ui({THEME}): {n} checks, {fails} failed'); sys.exit(bool(fails))
