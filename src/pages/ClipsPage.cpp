#include "ClipsPage.h"
#include "NeutralWin32.h"
#include "core/App.h"
#include "core/Format.h"
#include "../ipc/Ipc.h"

using namespace air::ui;
using namespace arecord;

namespace {

// 服务离线横幅高度（96 DPI 设计值）。离线时内容区顶部显示一条红色告警条。
// 用 Px() 换算后再用，见 OnLayout / OnPaint。
constexpr int kBannerH = 28;

// 自适应分页的上限：窗口再高，一页也不堆成几百行（页码太少反而难定位）。
constexpr int kMaxPageSize = 40;

// 列表行内三个操作钮的几何，以「行的左上角」为原点。
//
// 绘制时整体平移到行矩形，命中时直接用行内坐标比较 —— 两边必须是同一
// 个函数：LISTBOX 给页面的点击坐标是行内坐标，而 ItemRect() 是客户区
// 坐标，直接拿客户区的矩形去比行内坐标，除了列表最顶上那一行（top=0），
// 其余每一行的图标都是错位的（点不到，也悬停不上）。
void OpRects(int itemW, air::ui::Rect out[3])
{
    // 与卡片一致的左右内缩：左 2 / 右 6，顶 3，底 9（96 DPI 设计值）
    const int right = itemW - Px(6);
    int bx = right - Px(12) - 3 * Px(26) - 2 * Px(6);
    for (int i = 0; i < 3; ++i) {
        out[i] = air::ui::Rect{ bx, Px(3) + Px(15), bx + Px(26), Px(3) + Px(41) };
        bx += Px(32);
    }
}

} // namespace

// ============================================================
// 创建与显隐
// ============================================================
void ClipsPage::CreateControls()
{
    // 自绘 TextBox 自带边框与垂直居中（textRc = 客户区减 unit 内边距），
    // 页面不再画外框、也不再为原生 EDIT 的行为把控件压到一行高。

    // ---- 搜索框 ----
    m_search = &CreateTextBox({ IDC_SEARCH_EDIT, false,
                                L"搜索内容和备注…", FontRole::Body });

    // ---- 搜索框右侧 Ctrl+Shift+V 提示（自绘小块，鼠标穿透到搜索框） ----
    m_searchChip = &CreateCustom({ IDC_SEARCH_CHIP, true });
    m_searchChip->OnPaint([](Canvas& g, const air::ui::Rect& rc) {
        air::ui::Rect r = { rc.left + 1, rc.top, rc.right - 1, rc.bottom };
        g.FillRound(r, Pal().chipBg, Px(4));
        g.Stroke(r, Pal().chipBorder, Px(4));
        air::ui::Rect rk = { r.left + Px(6), r.top, r.right - Px(4), r.bottom };
        g.Text(rk, L"Ctrl+Shift+V", FontRole::Meta, RGB(110, 116, 125),
               DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
    });

    // ---- 搜索框「×」清空：覆盖在搜索框上、chip 左侧，仅文本非空时显示
    //      （SyncSearchClearButton 由 OnCommand 的 EN_CHANGE 驱动）----
    m_searchClear = &CreateCustom({ IDC_SEARCH_CLEAR, false });
    m_searchClear->OnPaint([this](Canvas& g, const air::ui::Rect& rc) {
        const Palette& p = Pal();
        const bool hov   = m_searchClear->Hovered();
        const bool press = m_searchClear->Pressed();
        if (hov || press)
            g.FillRound(rc, press ? p.chipBg : p.active,
                        (rc.bottom - rc.top) / 2);
        // 两笔对角线画「×」（Canvas 无直线 API，走 GDI 逃生舱）
        air::ui::DeviceContextHandle hdc = g.Native();
        HGDIOBJ oldPen = SelectObject(
            arecord::detail::Dc(hdc), CreatePen(PS_SOLID, Px(2), press ? p.text : p.textSub));
        const int cx = (rc.left + rc.right) / 2;
        const int cy = (rc.top + rc.bottom) / 2;
        const int a  = (rc.bottom - rc.top) / 2 - Px(5);   // × 约 10px 见方（96 DPI）
        MoveToEx(arecord::detail::Dc(hdc), cx - a, cy - a, nullptr); LineTo(arecord::detail::Dc(hdc), cx + a, cy + a);
        MoveToEx(arecord::detail::Dc(hdc), cx - a, cy + a, nullptr); LineTo(arecord::detail::Dc(hdc), cx + a, cy - a);
        SelectObject(arecord::detail::Dc(hdc), oldPen);
        DeleteObject(oldPen);
    });
    m_searchClear->OnClick([this] {
        // SetText("") → EN_CHANGE（TextBox 现统一发出）→ SearchPlugin 250ms
        // 防抖 → RefreshData（清掉筛选、列表恢复全量）；焦点还回搜索框
        m_search->SetText(L"");
        m_search->Focus();
    });

    // ---- 记录列表 ----
    m_list = &CreateListBox({ IDC_LIST, Px(54) });
    // 多选（第 3 项）：Ctrl/Shift+点击语义由 ListBox 处理（wParam 修饰位）；
    // 页面维护 m_selEntry 作为「主选项」驱动详情面板，右键菜单给批量操作。
    m_list->SetMultiSelect(true);
    // 3c 分页探针子窗口（仅承载稳定屏幕矩形供跨进程驱动点击分页条）。
    // 刻意**不**带 WS_VISIBLE：Static 会用父窗口背景刷子铺满自己的矩形，
    // 一旦可见就会盖住分页条，切到别的页面后还会把这块灰底留在新页面上。
    // 探针矩形用 GetWindowRect / GetDlgItem 就能取到，不需要真的显示。
    m_pagerProbe = CreateWindowExW(0, L"Static", L"", WS_CHILD,
                                   0, 0, 0, 0, arecord::detail::Hwnd(ParentWnd()),
                                   (HMENU)(INT_PTR)IDC_PAGER_PROBE,
                                   GetModuleHandleW(nullptr), nullptr);
    m_list->onPaintItem = [this](Canvas& g, const ListItemDraw& it) {
        DrawListRow(g, it);
    };
    m_list->onPaintEmpty = [](Canvas& g, const air::ui::Rect& rc) {
        EmptyState st;
        st.title = L"暂无记录";
        st.steps = L"①  复制任意文字 —— 自动存入这里\n"
                   L"②  双击任意条目 —— 复制回剪贴板\n"
                   L"③  点击右上角「＋ 手动录入」—— 添加并写备注";
        st.foot  = L"关闭窗口后仍在后台记录 · Ctrl+Shift+V 随时呼出";
        g.EmptyState(rc, st);
    };
    m_list->onSelectChanged = [this](int sel) {
        if (sel < 0 || sel >= (int)m_rows.size() || m_rows[sel].header) return;
        m_selEntry = (int)m_rows[sel].entry;
        // 备注编辑态跟随选中（否则编辑框停留旧记录、保存写错 id）
        SwitchNoteEditTarget(m_selEntry);
        InvalidateRegion(m_rcDetail);
    };
    m_list->onDoubleClicked = [this](int sel) {
        if (sel < 0 || sel >= (int)m_rows.size() || m_rows[sel].header) return;
        const std::vector<UiEntry>& entries = m_app.Entries();
        if (m_rows[sel].entry >= entries.size()) return;
        const std::wstring resp = m_app.Ipc().Request(
            L"COPY\t" + ipc::EscapeField(entries[m_rows[sel].entry].content));
        if (resp.rfind(L"OK", 0) == 0)
            m_app.Toast(L"已复制", L"内容已写入系统剪贴板");
        else
            m_app.Toast(L"复制失败", L"服务未响应，请稍后重试", false);
    };
    m_list->onItemClicked = [this](int item, air::ui::Point ptInItem) -> bool {
        if (item < 0 || item >= (int)m_rows.size()) return false;
        if (m_rows[item].header) return true;   // 分组头不可选

        air::ui::Rect rc = m_list->ItemRect(item);
        air::ui::Rect rb[3];
        OpRects(rc.right - rc.left, rb);
        for (int op = 0; op < 3; ++op) {
            if (arecord::detail::Hit(rb[op], ptInItem)) {
                OnListOp((int)m_rows[item].entry, op);
                return true;
            }
        }
        return false;
    };
    m_list->onContextMenu = [this](air::ui::Point screenPt, int item) {
        int entryIdx = -1;
        if (item >= 0 && item < (int)m_rows.size() && !m_rows[item].header) {
            entryIdx = (int)m_rows[item].entry;
            m_list->SetSelection(item);
            InvalidateRegion(m_rcDetail);
        }
        ShowItemMenu(screenPt, entryIdx);
    };
    // 行内三个操作钮只在悬停时出现；指针在同一行里从一个钮移到另一个
    // 钮，LISTBOX 不会重画（它只认"换行"），所以逐个钮的高亮必须靠这条
    // 回调自己失效。
    m_list->onHoverMove = [this](int row, air::ui::Point ptInItem) {
        SyncHoverOp(row, ptInItem);
    };

    // ---- 备注（表单卡，单行） ----
    m_noteEdit = &CreateTextBox({ IDC_NOTE_EDIT, false,
                                  L"备注（可选）", FontRole::Body });

    // ---- 备注（详情面板，多行） ----
    // 多行：备注显示区本就折行，单行框无法编辑长备注；
    // 字号与显示态一致（12px），进入编辑时换行位置不跳动。
    m_noteMulti = &CreateTextBox({ IDC_NOTE_MULTI, true,
                                   L"输入备注…", FontRole::Meta });
    m_noteMulti->OnKey([this](VirtualKey vk, bool ctrl, bool) -> bool {
        if (vk == vkey::Escape && m_editingId) { CancelNoteEdit(); return true; }
        if (vk == vkey::Return && ctrl && m_editingId) {
            SaveNoteEdit(); return true;
        }
        return false;
    });

    // ---- 手动录入（多行） ----
    m_manualEdit = &CreateTextBox({ IDC_MANUAL_EDIT, true,
                                    L"输入要保存的内容…", FontRole::Body });
    m_manualEdit->OnKey([this](VirtualKey vk, bool ctrl, bool) -> bool {
        // Ctrl+Enter 由 ManualEntryPlugin 的子类化处理（它后装、先收到消息）
        if (vk == vkey::Escape && m_formOpen) { ToggleForm(false); return true; }
        (void)ctrl;
        return false;
    });

    // ---- 主按钮 ----
    m_saveBtn = &CreateButton({ IDC_SAVE_BUTTON, L"保存记录",
                                BtnStyle::Primary });
}

void ClipsPage::OnAttach(Shell& shell)
{
    (void)shell;
    CreateControls();
    SyncVisibility();
}

void ClipsPage::OnDetach()
{
    // 子控件（Widget）随父窗口销毁，无需手工清理
}

void ClipsPage::OnShow(bool shown)
{
    m_visible = shown;

    if (!shown) {
        SyncVisibility();
        // 不要 KillTimer(TIMER_REFRESH_NOTIFY)：那条防抖定时器属于应用层
        // 的共享数据刷新，页面切走时取消它会把挂起的刷新整个丢掉。
        return;
    }

    // 挂起重绘 → 布局 + 显隐一次完成 → 恢复（无双帧闪烁）
    BatchDraw(false);
    Relayout();
    SyncVisibility();
    BatchDraw(true);

    m_app.RefreshData();
}

void ClipsPage::SyncVisibility()
{
    if (!m_search) return;

    bool show = m_visible;
    m_search->Show(show);
    m_searchChip->Show(show);
    SyncSearchClearButton();
    m_list->Show(show);

    bool form = show && m_formOpen && !m_editingId;
    bool edit = show && (m_editingId != 0);

    m_manualEdit->Show(form);
    m_noteEdit->Show(form);
    m_noteMulti->Show(edit);
    m_saveBtn->Show(form || edit);
}

void ClipsPage::OnLayout(const air::ui::Rect& content)
{
    // 服务离线时顶部让出横幅高度，内容整体下移；横幅在 OnPaint 画。
    m_bannerH = m_app.IsServiceOffline() ? Px(kBannerH) : 0;
    m_content = content;
    m_content.top += m_bannerH;
    Relayout();
}

// ============================================================
// 布局（8px 栅格）
// ============================================================
void ClipsPage::Relayout()
{
    if (!m_search || m_content.right <= m_content.left) return;

    const Metrics& m = Mx();
    air::ui::Rect content = m_content;

    // ---- 工具条：搜索框 ----
    int searchW = Px(320);
    if (searchW > content.right - content.left - Px(420))
        searchW = content.right - content.left - Px(420);
    if (searchW < Px(160)) searchW = Px(160);

    const int kSearchBoxH = m.searchH;
    m_rcSearchBox = { content.left, content.top,
                      content.left + searchW, content.top + kSearchBoxH };

    m_search->Move(m_rcSearchBox.left, m_rcSearchBox.top,
                   searchW, kSearchBoxH);

    // 快捷键提示 chip：右对齐，与搜索框同高居中
    {
        int chipW = m_shell->MeasureTextWidth(L"Ctrl+Shift+V",
                                              FontRole::Meta) + Px(12);
        int chipH = Px(18);
        int cx = m_rcSearchBox.right - chipW - Px(6);
        int cy = m_rcSearchBox.top + (kSearchBoxH - chipH) / 2;
        m_searchChip->Move(cx, cy, chipW, chipH);
    }

    // 「×」清空：chip 左侧（几何常驻，显示/右内边距由 SyncSearchClearButton
    // 按文本状态决定——避免每次 Relayout 都重测 chip 宽度）
    if (m_searchClear) {
        int chipW = m_shell->MeasureTextWidth(L"Ctrl+Shift+V",
                                              FontRole::Meta) + Px(12);
        const int sz = Px(22);
        int cx = m_rcSearchBox.right - chipW - Px(6) - sz - Px(4);
        int cy = m_rcSearchBox.top + (kSearchBoxH - sz) / 2;
        m_rcSearchClear = { cx, cy, cx + sz, cy + sz };
        m_searchClear->Move(cx, cy, sz, sz);
    }
    SyncSearchClearButton();

    m_rcAddBtn = { content.right - Px(112), content.top + Px(1),
                   content.right, content.top + Px(35) };

    // ---- 类型筛选胶囊 ----
    {
        const wchar_t* labels[4] = { L"全部", L"文本", L"链接", L"手动" };
        int cx = content.left + searchW + Px(14);
        int cy = content.top + Px(4);
        for (int i = 0; i < 4; ++i) {
            int w = m_shell->MeasureTextWidth(labels[i], FontRole::Meta);
            m_rcChips[i] = { cx, cy, cx + w + Px(24), cy + Px(28) };
            cx = m_rcChips[i].right + Px(8);
        }
    }

    // ---- 详情面板 / 列表区 ----
    const int kDetailW = Px(300);
    m_rcDetail = { content.right - kDetailW, content.top + Px(48),
                   content.right, content.bottom };
    m_rcListCard = { content.left, content.top + Px(48),
                     m_rcDetail.left - Px(14), content.bottom };

    // ---- 表单卡 ----
    const int FormH = Px(194);
    if (m_formOpen || m_editingId) {
        m_rcFormCard = { m_rcListCard.left, m_rcListCard.bottom - FormH,
                         m_rcListCard.right, m_rcListCard.bottom };
    } else {
        m_rcFormCard = m_rcListCard;
    }

    air::ui::Rect rcList = m_rcListCard;
    if (m_formOpen) rcList.bottom = m_rcFormCard.top - Px(10);

    // 3c：分页条占列表卡片底部一条（list 只占上方，页面在条上自绘页码）。
    const int kPagerH = Px(76);
    m_rcPager = { m_rcListCard.left + Px(12), m_rcListCard.bottom - kPagerH,
                  m_rcListCard.right - Px(12), m_rcListCard.bottom - Px(8) };
    if (!m_formOpen && m_rcPager.bottom > m_rcPager.top)
        rcList.bottom = m_rcPager.top - Px(6);
    if (rcList.bottom < rcList.top + m.groupH)
        rcList.bottom = rcList.top + m.groupH;
    m_list->Move(rcList.left, rcList.top,
                 rcList.right - rcList.left, rcList.bottom - rcList.top);

    // 3c：每页条数按列表可视高度重算（窗口缩放 / DPI 变化 / 表单卡开合都会
    // 改变这条高度）。容量没变时是纯比较，不重填列表。
    UpdatePageSize(rcList.bottom - rcList.top);

    // 分页条探针：0x0 Static 放在分页条中心（跨进程驱动取矩形用）。
    // 保持隐藏（见 CreateControls）：SetWindowPos 对隐藏子窗口同样有效，
    // 加 SWP_SHOWWINDOW 会让它重新出现并盖住分页条。
    if (m_pagerProbe) {
        SetWindowPos(arecord::detail::Hwnd(m_pagerProbe), nullptr,
                     m_rcPager.left,
                     m_rcPager.top,
                     m_rcPager.right - m_rcPager.left,
                     m_rcPager.bottom - m_rcPager.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // ---- 表单卡内部控件 ----
    if (m_formOpen && !m_editingId) {
        int fx = m_rcFormCard.left + Px(16);
        int fw = (m_rcFormCard.right - m_rcFormCard.left) - Px(32);
        int contentY = m_rcFormCard.top + Px(16) + Px(22) + Px(8);
        m_rcManualBox = { fx, contentY, fx + fw, contentY + Px(88) };
        m_manualEdit->Move(fx, contentY, fw, Px(88));

        int rowY = contentY + Px(88) + Px(12);
        int btnW = Px(96);
        m_rcNoteBox = { fx, rowY, fx + fw - btnW - Px(12), rowY + m.inputH };
        m_noteEdit->Move(m_rcNoteBox.left, m_rcNoteBox.top,
                         m_rcNoteBox.right - m_rcNoteBox.left, m.inputH);
        m_saveBtn->Move(fx + fw - btnW, rowY, btnW, m.inputH);
        m_rcFormClose = { m_rcFormCard.right - Px(62), m_rcFormCard.top + Px(14),
                          m_rcFormCard.right - Px(16), m_rcFormCard.top + Px(36) };
        m_rcNoteMulti = {};
    }
    // ---- 备注编辑态：多行框覆盖详情面板备注区 ----
    else if (m_editingId && m_rcDetail.right > m_rcDetail.left) {
        air::ui::Rect nb = DetailNoteBox(m_rcDetail);
        m_rcNoteMulti = nb;
        // 自绘控件自带边框，直接铺满备注区（不再为父窗口边框内缩）
        m_noteMulti->Move(nb.left, nb.top,
                          nb.right - nb.left, nb.bottom - nb.top);
        m_saveBtn->Move(m_rcDetail.left + Px(16), nb.bottom + Px(10),
                        Px(96), Px(30));
        m_rcFormClose = {};
        m_rcNoteBox = {};
        m_rcManualBox = {};
    } else {
        m_rcNoteBox = {};
        m_rcNoteMulti = {};
        m_rcManualBox = {};
    }
}

// 详情面板「备注」框几何（布局与绘制共用）
air::ui::Rect ClipsPage::DetailNoteBox(air::ui::Rect d)
{
    int y = d.top + Px(14);        // "详情"
    y += Px(20) + Px(10);          // 类型胶囊
    y += Px(22) + Px(10);          // 内容框
    y += Px(96) + Px(14);          // "属性"
    y += Px(18) + Px(4);           // 属性行
    y += 4 * Px(22) + Px(12);      // "备注"
    y += Px(18) + Px(8);           // 备注框
    return { d.left + Px(16), y, d.right - Px(16), y + Px(64) };
}

// ============================================================
// 数据
// ============================================================
std::wstring ClipsPage::GetSearchText()
{
    return m_search ? m_search->Text() : std::wstring();
}

void ClipsPage::SyncSearchClearButton()
{
    if (!m_searchClear || !m_search) return;

    const bool nonEmpty = !m_search->Text().empty();
    m_searchClear->Show(m_visible && nonEmpty);

    // 搜索框右内边距 = chip 区域（常驻）+ 清空按钮（非空时）。
    // 文字最多排到可见内容区左缘，任何时刻都不被上层控件压住。
    int chipW = m_shell->MeasureTextWidth(L"Ctrl+Shift+V", FontRole::Meta) + Px(12);
    m_search->SetRightInset(chipW + Px(10) + (nonEmpty ? Px(22) + Px(4) : 0));
}

int ClipsPage::TypeOfEntry(const UiEntry& e)
{
    if (e.source == L"Manual") return 3;
    const std::wstring& c = e.content;
    auto starts = [&c](const wchar_t* p) {
        size_t n = wcslen(p);
        return c.size() >= n && _wcsnicmp(c.c_str(), p, n) == 0;
    };
    if (starts(L"http://") || starts(L"https://") ||
        starts(L"www.") || starts(L"ftp://"))
        return 2;
    return 1;
}

// 纯 IPC：请求 LIST 并把响应解析成本地 vector<UiEntry>。不调用 SetEntries、
// 不写任何 App 成员——共享状态 m_entries 只在 UI 线程（WM_APP+6 / RefreshList）
// 写入。后台刷新线程经此拉数据，返回给 App::RefreshWorker 封进 RefreshResult。
std::vector<UiEntry> ClipsPage::FetchEntries(const std::wstring& filter, bool* outOk)
{
    std::vector<UiEntry> entries;

    std::wstring resp = m_app.Ipc().Request(L"LIST\t" + ipc::EscapeField(filter));

    bool ok = false;
    if (!resp.empty()) {
        auto lines = ipc::SplitLines(resp);
        if (!lines.empty() && lines[0] == L"OK") {
            ok = true;
            for (size_t i = 1; i < lines.size(); ++i) {
                if (lines[i] == L"END") break;
                auto f = ipc::SplitTabs(lines[i]);
                if (f.size() < 5) continue;
                UiEntry e;
                e.id        = _wtoi64(f[0].c_str());
                e.source    = f[1];
                e.createdAt = f[2];
                e.note      = ipc::UnescapeField(f[3]);
                e.content   = ipc::UnescapeField(f[4]);
                entries.push_back(std::move(e));
            }
        }
    }
    if (outOk) *outOk = ok;
    return entries;
}

// 同步路径（UI 线程，用户主动操作）：拉取 + 写共享快照 + 重建列表一次完成。
// 这里写 m_app.Entries() 是允许的——RefreshList 只在 UI 线程被调用。
void ClipsPage::RefreshList(const std::wstring& filter)
{
    bool ok = false;
    std::vector<UiEntry> entries = FetchEntries(filter, &ok);
    m_app.SetEntries(std::move(entries));

    // 离线态保持红色告警文案，不显示误导性的「服务未连接」。
    m_shell->SetStatus(
        m_app.IsServiceOffline() ? L"服务不可用 · 剪贴板记录暂存本地 · 恢复后自动同步"
                                 : (ok ? L"记录中" : L"服务未连接"),
        ok && !m_app.IsServiceOffline());

    ApplyEntries();
}

// DPI 变化后按新度量重切当前页并重填（不重取数据）。行高 groupH/itemH 在
// AddItem 时按当时 Mx() 取定（像素值），DPI 变了若复用旧行，高 DPI 下行高
// 偏小、命中/选中错位。纯内存、无 IPC：离线也能跑（离线时绝不能 RefreshList，
// 那会 FetchEntries 拿到空集、把现成列表清掉）。
// 不能走 ApplyPage(keepPage)：它以「页号未变」早退，行高永远不会刷新。
void ClipsPage::RebuildListForDpi()
{
    if (!m_list) return;
    SliceRowsForPage();
    FillList();
}

// 3c 分页：把全量行模型 m_rowsAll 按每页 m_pageSize 条「条目行」切成
// 当前页的 m_rows。分组头不占页容量预算：一个条目行顶格，后面若跨组
// 再补一条分组头（即页内可能比 m_pageSize 多几行头，至多 3 个头）。
// 行高都在此刻取 Mx()（DPI 变化后 SliceRowsForPage 会被重建调用重取）。
void ClipsPage::SliceRowsForPage()
{
    // 统计条目行数（m_rowsAll 里 header=false 的行）
    if (m_pageSize < 1) m_pageSize = 10;
    int entries = 0;
    for (const Row& r : m_rowsAll) if (!r.header) ++entries;
    m_pageCount = (entries + m_pageSize - 1) / m_pageSize;
    if (m_pageCount < 1) m_pageCount = 1;
    if (m_page < 1) m_page = 1;
    if (m_page > m_pageCount) m_page = m_pageCount;

    m_rows.clear();
    const int first = (m_page - 1) * m_pageSize;   // 本页第一条条目的序号
    int seen = 0;
    const int last = first + m_pageSize;
    for (const Row& r : m_rowsAll) {
        if (r.header) {
            if (seen >= first && seen < last)
                m_rows.push_back(r);
        } else {
            if (seen >= first && seen < last)
                m_rows.push_back(r);
            ++seen;
        }
    }
}

// 3c：每页条数跟随列表可视高度（用分页代替滚动条）。先扣掉 3 条分组头的
// 预算——一页最多跨 3 个分组（今天 / 昨天 / 更早），分组头不占条目预算，
// 不从高度里预留就会有分组头的页多出一行、末行被列表底边裁掉。
// 返回 true 表示容量确实变了（已重切本页并重填）。
bool ClipsPage::UpdatePageSize(int listH)
{
    if (!m_list || listH <= 0) return false;
    const int groupH = Mx().groupH;
    const int itemH  = Mx().itemH > 0 ? Mx().itemH : 1;
    int fit = (listH - 3 * groupH) / itemH;
    if (fit < 1) fit = 1;
    if (fit > kMaxPageSize) fit = kMaxPageSize;
    if (fit == m_pageSize) return false;
    m_pageSize = fit;
    SliceRowsForPage();          // 按新容量重算页数并夹紧 m_page
    FillList();
    return true;
}

// 3c：按当前行高把当前页灌进 ListBox。选中优先保持 m_selEntry（跨页重置
// 后按条目序号重新定位），找不到就选本页第一条；顺带同步备注编辑目标。
// 整段夹在 ScopedBatch 里：Reset + N×AddItem 期间不做任何呈现，结束时只
// 提交一帧（原生控件逐步刷新会闪过「整块擦成底色 → 逐行画回来」）。
void ClipsPage::FillList()
{
    if (!m_list) return;
    ListBox::ScopedBatch batch(m_list);
    m_list->Reset();
    int selRow = -1, firstEntryRow = -1;
    for (size_t r = 0; r < m_rows.size(); ++r) {
        int idx = m_list->AddItem(m_rows[r].header ? Mx().groupH : Mx().itemH, r);
        if (!m_rows[r].header) {
            if (firstEntryRow < 0) firstEntryRow = idx;
            if ((int)m_rows[r].entry == m_selEntry) selRow = idx;
        }
    }

    // 选中态：优先保持原选中，否则选第一条
    int curSel = m_list->Selection();
    if (selRow >= 0 && curSel != selRow) {
        m_list->SetSelection(selRow);
    } else if (selRow < 0 && firstEntryRow >= 0) {
        m_list->SetSelection(firstEntryRow);
        selRow = firstEntryRow;
    }
    if (selRow >= 0 && selRow < (int)m_rows.size() && !m_rows[selRow].header)
        m_selEntry = (int)m_rows[selRow].entry;
    else if (firstEntryRow < 0)
        m_selEntry = -1;

    // 选中迁移（条目被删 / 被筛掉 / 被挤到别页）时同步备注编辑态
    SwitchNoteEditTarget(m_selEntry);

    m_list->Invalidate();
    if (m_visible && m_shell->CurrentPageId() == 1)
        InvalidateRegion(m_rcDetail);
}

// 3c：翻页。code = PaginationSlot.page（-2 上一页 / -1 下一页 / >0 页号）。
// 不改数据指纹，只让当前页切片换成目标页。
void ClipsPage::ApplyPage(int code)
{
    int want = m_page;
    if (code == -2) want = m_page - 1;
    else if (code == -1) want = m_page + 1;
    else if (code > 0) want = code;
    if (want < 1) want = 1;
    if (want > m_pageCount) want = m_pageCount;
    if (want == m_page) return;
    m_page = want;
    SliceRowsForPage();
    FillList();
}

// 仅从应用层共享快照（m_app.Entries()）重建分组行模型与列表，不做任何
// Request。必须只在 UI 线程调用（操作 ListBox 控件）；数据本身由后台
// 刷新线程写好、经 WM_APP+6 回 UI 线程后再进这里。
void ClipsPage::ApplyEntries()
{
    const std::vector<UiEntry>& all = m_app.Entries();

    if (!m_list) return;

    // 数据指纹 = 数量 + 首条/末条 id + 类型筛选。若与上次应用的一致，
    // 说明条目没变（例如切页回来自带一次刷新，但数据与离开时相同），
    // 此时 ListBox 已是现成的，跳过 Reset + 逐行 AddItem——大列表时这段
    // 逐行 LB_ADDSTRING 是 UI 线程卡顿主因。
    long long fp = (long long)m_typeFilter;
    if (!all.empty()) {
        fp = fp * 1000003 + (long long)all.size() * 31 +
             all.front().id * 7 + all.back().id;
    }
    if (fp == m_appliedFp && !m_rows.empty()) {
        // 条目未变：保留现成列表，仅收尾选中/详情备注编辑态。
        if (m_visible && m_shell->CurrentPageId() == 1)
            InvalidateRegion(m_rcDetail);
        return;
    }
    m_appliedFp = fp;   // 记录本次指纹；下次未变则跳过重建
    m_page = 1;        // 3c：数据/筛选变了 → 回到首页（翻页走 ApplyPage，不改指纹）

    // ---- 行模型：分组头 + 条目（类型筛选在客户端本地做） ----
    // 3c：先在全量 m_rowsAll 上建行模型，再由 SliceRowsForPage() 按页
    // 切进 m_rows —— 分组头落哪一行会随页变，所以不能先切再分组。
    m_rowsAll.clear();
    m_hoverOp    = -1;    // 行下标即将全部作废
    m_hoverOpRow = -1;

    SYSTEMTIME now = {}, yst = {};
    GetLocalTime(&now);
    {
        FILETIME ft = {};
        SystemTimeToFileTime(&now, &ft);
        ULARGE_INTEGER u = { ft.dwLowDateTime, ft.dwHighDateTime };
        u.QuadPart -= 86400ULL * 10000000ULL;
        ft.dwLowDateTime = u.LowPart;
        ft.dwHighDateTime = u.HighPart;
        FileTimeToSystemTime(&ft, &yst);
    }
    const std::wstring today = fmt::Format(L"%04d-%02d-%02d",
                                           now.wYear, now.wMonth, now.wDay);
    const std::wstring yest  = fmt::Format(L"%04d-%02d-%02d",
                                           yst.wYear, yst.wMonth, yst.wDay);

    auto groupOf = [&](const std::wstring& ts) -> const wchar_t* {
        if (wcsncmp(ts.c_str(), today.c_str(), 10) == 0) return L"today";
        if (wcsncmp(ts.c_str(), yest.c_str(), 10) == 0)  return L"yest";
        return L"older";
    };

    for (size_t i = 0; i < all.size(); ++i) {
        const UiEntry& e = all[i];
        if (m_typeFilter && TypeOfEntry(e) != m_typeFilter) continue;

        const wchar_t* want = groupOf(e.createdAt);
        bool needHead = m_rowsAll.empty() || m_rowsAll.back().header;
        if (!needHead) {
            const std::wstring& prev = all[m_rowsAll.back().entry].createdAt;
            needHead = (wcscmp(groupOf(prev), want) != 0);
        }
        if (needHead) {
            if (wcscmp(want, L"today") == 0)      m_rowsAll.push_back({ true, L"今天", 0 });
            else if (wcscmp(want, L"yest") == 0)  m_rowsAll.push_back({ true, L"昨天", 0 });
            else                                  m_rowsAll.push_back({ true, L"更早", 0 });
        }
        m_rowsAll.push_back({ false, L"", i });
    }

    SliceRowsForPage();   // 3c：全量行模型 → 当前页切片（m_rows）+ 页计数

    // ---- 填充列表（行高：分组头 / 条目卡） ----
    FillList();
}

// ============================================================
// 绘制
// ============================================================
void ClipsPage::OnPaint(Canvas& g, const air::ui::Rect& content)
{
    // 离线态实时切换：按当前状态刷新横幅高度并重排（OnLayout 之外被调时
    // 也能让内容随横幅上下移动，命中测试与绘制保持一致）。
    const int wantBanner = m_app.IsServiceOffline() ? Px(kBannerH) : 0;
    if (wantBanner != m_bannerH) {
        m_bannerH = wantBanner;
        m_content = content;
        m_content.top += m_bannerH;
        Relayout();
    }

    if (m_bannerH > 0) {
        air::ui::Rect banner = { content.left, content.top,
                        content.right, content.top + m_bannerH };
        DrawOfflineBanner(g, banner);
    }

    DrawToolbar(g);
    if (m_formOpen && !m_editingId) DrawFormCard(g);
    DrawDetailPanel(g);

    // 3c: page bar at the bottom of the list card (hidden while the form is open)
    if (!m_formOpen && m_pageCount > 1 && m_rcPager.right > m_rcPager.left) {
        m_pagerState.page = m_page;
        m_pagerState.pageCount = m_pageCount;
        m_pagerState.base.disabled = false;
        g.Pagination(m_rcPager, m_pagerState);
    }
}

// 服务离线横幅：内容区顶部一条全宽红色告警条（红色底 + 白字）。
void ClipsPage::DrawOfflineBanner(Canvas& g, const air::ui::Rect& banner)
{
    const Palette& p = Pal();
    g.Fill(banner, p.error);
    air::ui::Rect rcTxt = { banner.left + Px(14), banner.top, banner.right - Px(14), banner.bottom };
    g.Text(rcTxt, L"服务不可用 · 剪贴板记录暂存本地 · 恢复后自动同步",
           FontRole::Body, p.textInverse,
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
}

void ClipsPage::DrawToolbar(Canvas& g)
{
    const Palette& p = Pal();
    const Metrics& m = Mx();

    // 类型筛选胶囊
    const wchar_t* chips[4] = { L"全部", L"文本", L"链接", L"手动" };
    for (int i = 0; i < 4; ++i) {
        air::ui::Rect r = m_rcChips[i];
        const bool on    = (m_typeFilter == i);
        const bool hov   = m_hot.Hovered(kHotChip + i);
        const bool press = m_hot.Pressed(kHotChip + i);

        air::ui::Color fill, border, txt;
        if (on) {
            // 选中态：实心主色，悬停提亮、按下压深（与主按钮同一套）
            fill   = press ? p.primaryDown : (hov ? p.primaryHover : p.primary);
            border = fill;
            txt    = p.textInverse;
        } else {
            // 未选中：白底 + 描边；悬停给一层主色浅底 + 主色描边，
            // 这是"可点"的信号，同时不会与选中态混淆（选中是实心的）
            fill   = press ? p.active : (hov ? p.primarySoft : p.surface);
            border = press ? p.primary : (hov ? p.hoverBorder : p.border);
            txt    = (hov || press) ? p.primaryText : RGB(78, 89, 105);
        }
        g.FillRound(r, fill, m.radiusPill);
        g.Stroke(r, border, m.radiusPill);
        // 字号必须与 Relayout 里量宽度用的角色一致（Meta）：换成 Button
        // 会让 14px 的字挤进按 12px 量的盒子，选中/悬停时文字还会跳一下。
        g.Text(r, chips[i], FontRole::Meta, txt,
               DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    }

    // 主按钮：＋ 手动录入
    {
        air::ui::Rect b = m_rcAddBtn;
        const bool hov   = m_hot.Hovered(kHotAddBtn);
        const bool press = m_hot.Pressed(kHotAddBtn);
        g.FillRound(b, press ? p.primaryDown
                             : (hov ? p.primaryHover : p.primary),
                    m.radiusMd);
        g.Text(b, L"＋ 手动录入", FontRole::Button, p.textInverse,
               DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    }
}

void ClipsPage::DrawFormCard(Canvas& g)
{
    const Palette& p = Pal();
    const Metrics& m = Mx();

    air::ui::Rect r = m_rcFormCard;
    g.FillRound(r, p.surface, m.radiusLg);
    g.Stroke(r, p.split, m.radiusLg);

    // 左侧主色竖条 + 标题
    air::ui::Rect bar = { r.left + Px(16), r.top + Px(20),
                          r.left + Px(19), r.top + Px(34) };
    g.Fill(bar, p.primary);

    air::ui::Rect rcFt = { r.left + Px(25), r.top + Px(16),
                           r.right - Px(80), r.top + Px(38) };
    g.Text(rcFt, L"添加记录", FontRole::Section, p.text,
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    // 收起：文字按钮没有边框，悬停靠一层浅底 + 文字提亮来表达"可点"
    {
        const bool hov   = m_hot.Hovered(kHotFormClose);
        const bool press = m_hot.Pressed(kHotFormClose);
        if (hov || press) {
            air::ui::Rect hb = m_rcFormClose;
            arecord::detail::Inflate(hb, Px(6), Px(1));
            g.FillRound(hb, press ? p.chipBg : p.active, m.radiusSm);
        }
        g.Text(m_rcFormClose, L"收起 ▴", FontRole::Meta,
               hov ? p.textSub : p.textFaint,
               DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    }

    // 输入框边框由自绘 TextBox 自管，页面不再画
}

void ClipsPage::DrawDetailPanel(Canvas& g)
{
    const Palette& p = Pal();
    const Metrics& m = Mx();
    air::ui::Rect d = m_rcDetail;
    if (d.right <= d.left) return;

    g.FillRound(d, p.surface, m.radiusLg);
    g.Stroke(d, p.split, m.radiusLg);

    const std::vector<UiEntry>& entries = m_app.Entries();
    if (m_selEntry < 0 || m_selEntry >= (int)entries.size()) {
        air::ui::Rect rcE = { d.left + Px(16), d.top, d.right - Px(16), d.bottom };
        g.Text(rcE, L"选择左侧条目查看详情", FontRole::Meta, p.textFaint,
               DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
        return;
    }
    const UiEntry& e = entries[m_selEntry];

    // "详情"
    air::ui::Rect rcCap = { d.left + Px(16), d.top + Px(14),
                            d.right - Px(16), d.top + Px(34) };
    g.Text(rcCap, L"详情", FontRole::Meta, RGB(143, 149, 158),
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    // 类型胶囊
    int t = TypeOfEntry(e);
    bool isFile = (t == 1) && e.content.size() >= 3 &&
                  e.content[1] == L':' && e.content[2] == L'\\';
    const wchar_t* typeName =
        (e.source == L"Manual") ? L"手动录入"
      : (t == 2) ? L"链接" : (isFile ? L"文件" : L"文本");
    std::wstring pill = std::wstring(typeName) +
                        (e.source == L"Manual" ? L" · 手动添加"
                                               : L" · 来自剪贴板");
    g.Tag(d.left + Px(16), d.top + Px(44), pill, FontRole::Meta,
          p.primarySoft, p.primaryText, m.tagH);

    // 内容框（灰底，多行折行）
    air::ui::Rect rcBox = { d.left + Px(16), d.top + Px(76),
                            d.right - Px(16), d.top + Px(172) };
    g.FillRound(rcBox, p.sunken, m.radiusLg);
    g.Stroke(rcBox, p.split, m.radiusLg);
    air::ui::Rect rcContent = { rcBox.left + Px(12), rcBox.top + Px(10),
                       rcBox.right - Px(12), rcBox.bottom - Px(10) };
    g.TextBlock(rcContent, e.content, FontRole::Meta, RGB(51, 56, 63));

    // 属性
    air::ui::Rect rcSec = { d.left + Px(16), d.top + Px(186),
                            d.right - Px(16), d.top + Px(204) };
    g.Text(rcSec, L"属性", FontRole::Meta, RGB(143, 149, 158),
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    std::wstring src = (e.source == L"Manual") ? L"手动录入" : e.source;
    const wchar_t* keys[4] = { L"来源应用", L"记录时间", L"内容类型", L"字符数" };
    std::wstring vals[4] = {
        src, e.createdAt, typeName,
        std::to_wstring((long)e.content.size()),
    };
    int ry = d.top + Px(208);
    for (int i = 0; i < 4; ++i) {
        air::ui::Rect rcK = { d.left + Px(16), ry, d.left + Px(84), ry + Px(22) };
        g.Text(rcK, keys[i], FontRole::Meta, p.textFaint,
               DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
        air::ui::Rect rcV = { d.left + Px(88), ry, d.right - Px(16), ry + Px(22) };
        g.Text(rcV, vals[i], FontRole::Meta, RGB(78, 89, 105),
               DT_SINGLELINE | DT_LEFT | DT_VCENTER |
               DT_END_ELLIPSIS | DT_NOPREFIX);
        ry += Px(22);
    }

    // 备注：标签压在备注框上沿，几何取自同一个 DetailNoteBox，
    // 非整数缩放（如 125% / 175%）下也不会与框错位。
    air::ui::Rect nb = DetailNoteBox(d);
    air::ui::Rect rcNs = { d.left + Px(16), nb.top - Px(26),
                           d.right - Px(16), nb.top - Px(8) };
    bool noteEditing = (m_editingId != 0);
    g.Text(rcNs,
           noteEditing ? L"备注（编辑中，Esc 取消）" : L"备注（点击编辑）",
           FontRole::Meta, RGB(143, 149, 158),
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    if (noteEditing) {
        // 编辑态：外观由自绘 m_noteMulti 自己画（白底+实线+焦点态），
        // 不再画旧备注，避免与编辑内容重叠
    } else {
        // 虚线框 = "点我就能写"，悬停时描边提亮，让它看起来确实可以点
        const bool hov = m_hot.Hovered(kHotNoteBox);
        g.FillRound(nb, hov ? p.surface : p.noteBg, m.radiusMd);
        g.StrokeDashed(nb, hov ? p.hoverBorder : p.noteBorder, m.radiusMd);
        air::ui::Rect rcNote = { nb.left + Px(10), nb.top + Px(8),
                                 nb.right - Px(10), nb.bottom - Px(8) };
        g.TextBlock(rcNote, e.note, FontRole::Meta, RGB(100, 106, 115));
    }

    // 底部操作
    int bw = (d.right - d.left - Px(32) - Px(16)) / 3;
    int by = d.bottom - Px(46);
    m_rcDBtn[0] = { d.left + Px(16), by, d.left + Px(16) + bw, by + Px(32) };
    m_rcDBtn[1] = { m_rcDBtn[0].right + Px(8), by,
                    m_rcDBtn[0].right + Px(8) + bw, by + Px(32) };
    m_rcDBtn[2] = { m_rcDBtn[1].right + Px(8), by, d.right - Px(16), by + Px(32) };

    g.Button(m_rcDBtn[0], L"复制内容", BtnStyle::Primary,
             m_hot.Hovered(kHotDBtn + 0), m_hot.Pressed(kHotDBtn + 0));
    g.Button(m_rcDBtn[1], L"备注", BtnStyle::Secondary,
             m_hot.Hovered(kHotDBtn + 1), m_hot.Pressed(kHotDBtn + 1));
    g.Button(m_rcDBtn[2], L"删除", BtnStyle::Danger,
             m_hot.Hovered(kHotDBtn + 2), m_hot.Pressed(kHotDBtn + 2));
}

void ClipsPage::DrawListRow(Canvas& g, const ListItemDraw& item)
{
    const Palette& p = Pal();
    const Metrics& m = Mx();

    air::ui::Rect rc = item.rc;
    bool selected = item.selected;
    bool hovered  = item.hovered;

    if (item.index < 0 || item.index >= (int)m_rows.size()) return;
    const Row& row = m_rows[item.index];

    // ---- 分组头 ----
    if (row.header) {
        int cy = rc.top + Px(15);
        int w = g.MeasureWidth(row.label, FontRole::Meta);
        g.Text(air::ui::Rect{ rc.left + Px(4), rc.top, rc.right, rc.bottom }, row.label,
               FontRole::Meta, RGB(143, 149, 158),
               DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
        g.HLine(rc.left + Px(12) + w + Px(10), rc.right - Px(4), cy, RGB(233, 236, 241));
        return;
    }

    // ---- 条目卡片 ----
    const std::vector<UiEntry>& entries = m_app.Entries();
    if (row.entry >= entries.size()) return;
    const UiEntry& e = entries[row.entry];

    air::ui::Rect card = { rc.left + Px(2), rc.top + Px(3),
                           rc.right - Px(6), rc.bottom - Px(9) };
    g.FillRound(card, p.surface, m.radiusLg);
    g.Stroke(card,
             selected ? p.primary : (hovered ? p.hoverBorder : p.split),
             m.radiusLg);
    if (selected) {
        air::ui::Rect ring = { card.left - 1, card.top - 1,
                      card.right + 1, card.bottom + 1 };
        g.Stroke(ring, p.selectRing, m.radiusLg + 1);
    }

    // 类型图标块 34px
    int t = TypeOfEntry(e);
    bool isFile = (t == 1) &&
        ((e.content.size() >= 3 && e.content[1] == L':' && e.content[2] == L'\\') ||
         (e.content.compare(0, 2, L"\\\\") == 0));
    const wchar_t* glyph;
    air::ui::Color icBg, icTx;
    if (e.source == L"Manual") {
        glyph = L"\xE70F"; icBg = RGB(243, 238, 255); icTx = RGB(123, 97, 255);
    } else if (t == 2) {
        glyph = L"\xE71B"; icBg = RGB(255, 243, 224); icTx = RGB(232, 137, 12);
    } else if (isFile) {
        glyph = L"\xE8B7"; icBg = RGB(230, 244, 241); icTx = RGB(15, 163, 127);
    } else {
        glyph = L"\xE8A5"; icBg = p.primarySoft; icTx = p.primary;
    }

    air::ui::Rect ic = { card.left + Px(10), card.top + Px(11),
                         card.left + Px(44), card.top + Px(45) };
    g.IconTile(ic, glyph, FontRole::IconLarge, icBg, icTx, Px(8));

    int tx = ic.right + Px(12);

    // 行1：内容 + 备注标签
    int line1Right = card.right - Px(12);
    if (hovered) line1Right -= 3 * Px(26) + 2 * Px(6) + Px(6);

    if (!e.note.empty()) {
        std::wstring tagTxt = L"备注: " + e.note;
        if (tagTxt.size() > 30) tagTxt = tagTxt.substr(0, 30) + L"…";
        int tagW = g.MeasureWidth(tagTxt, FontRole::Meta) + Px(14);
        air::ui::Rect rcTag = { line1Right - tagW, card.top + Px(8), line1Right,
                       card.top + Px(26) };
        g.FillRound(rcTag, p.warnSoft, Px(4));
        g.Stroke(rcTag, p.warnBorder, Px(4));
        g.Text(rcTag, tagTxt, FontRole::Meta, p.warnText,
               DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS |
               DT_NOPREFIX);
        line1Right = rcTag.left - Px(8);
    }

    air::ui::Rect rcLine1 = { tx, card.top + Px(9), line1Right, card.top + Px(30) };
    g.TextRow(rcLine1, gfx::OneLine(e.content), FontRole::Body, p.text);

    // 行2：来源 · 时间 · 字符数
    std::wstring src = (e.source == L"Manual") ? L"手动录入" : e.source;
    std::wstring meta = src + L" · " + fmt::RelTime(e.createdAt) +
                        L" · " + std::to_wstring((long)e.content.size()) +
                        L" 字符";
    air::ui::Rect rcLine2 = { tx, card.top + Px(31), card.right - Px(12),
                              card.top + Px(52) };
    g.TextRow(rcLine2, meta, FontRole::Meta, p.textFaint);

    // 悬停操作钮：复制 / 备注 / 删除
    if (hovered) {
        const wchar_t* ops[3] = { L"\xE8C8", L"\xE70F", L"\xE74D" };
        air::ui::Rect rb[3];
        OpRects(rc.right - rc.left, rb);      // 行内坐标，与命中共用
        for (int i = 0; i < 3; ++i) {
            arecord::detail::Offset(rb[i], rc.left, rc.top);   // 平移到客户区再画
            const bool opHover =
                (m_hoverOpRow == item.index && m_hoverOp == i);
            air::ui::Color bg = p.iconTile;
            air::ui::Color fg = (i == 2) ? RGB(229, 72, 77) : RGB(90, 98, 112);
            if (opHover) {
                // 删除单独给一层淡红：误点代价高，颜色先提醒
                bg = (i == 2) ? p.errorSoft : p.selectFill;
                fg = (i == 2) ? p.errorText : p.primary;
            }
            g.FillRound(rb[i], bg, Px(6));
            g.Text(rb[i], ops[i], FontRole::Icon, fg,
                   DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
        }
    }
}

// ============================================================
// 交互
// ============================================================
bool ClipsPage::OnMouseDown(air::ui::Point pt)
{
    if (!m_visible) return false;

    // Shell 传相对内容区坐标；页面几何是客户区绝对坐标
    air::ui::Point abs = { pt.x + m_content.left, pt.y + m_content.top };

    // 3c: pager bar (list card bottom) - capture the pressed slot, act on release
    if (!m_formOpen && m_pageCount > 1 && arecord::detail::Hit(m_rcPager, abs)) {
        m_pagerState.page = m_page;
        m_pagerState.pageCount = m_pageCount;
        m_pagerHit = PaginationHitAt(abs);
        if (m_pagerHit != 0) { SetCapture(true); return true; }
    }

    // 自绘热区：按下只记状态，动作留到抬起时执行。这样才画得出"按下去"
    // 的那一帧，也才有桌面按钮的语义——按住拖出去松手 = 取消。
    if (const int hot = HitHot(abs)) {
        m_hot.Down(hot);
        SetCapture(true);          // 拖出窗口也要收到抬起
        m_shell->InvalidateContent();
        return true;
    }

    // 搜索框 / 备注框：视觉外框高于 EDIT 客户区，留白点击也要能进入输入状态
    if (m_rcSearchBox.right > m_rcSearchBox.left &&
        arecord::detail::Hit(m_rcSearchBox, abs)) {
        m_search->ClickAt(abs);
        return true;
    }
    if (m_rcNoteBox.right > m_rcNoteBox.left && arecord::detail::Hit(m_rcNoteBox, abs)) {
        m_noteEdit->ClickAt(abs);
        return true;
    }
    return false;
}

bool ClipsPage::OnMouseUp(air::ui::Point pt)
{
    air::ui::Point abs = { pt.x + m_content.left, pt.y + m_content.top };

    // 3c: pager - release inside the same slot commits the page change
    if (m_pagerHit != 0) {
        const int down = m_pagerHit;
        m_pagerHit = 0;
        SetCapture(false);
        if (PaginationHitAt(abs) == down) ApplyPage(down);
        return true;
    }

    if (!m_hot.Pressing()) return false;

    const int  hit     = HitHot(abs);
    const bool clicked = m_hot.Release(hit);
    SetCapture(false);

    if (clicked) ActivateHot(hit);
    else         m_shell->InvalidateContent();   // 拖走了：只把按下的样子收回来
    return true;
}

bool ClipsPage::OnMouseMove(air::ui::Point pt)
{
    if (!m_visible) return false;

    air::ui::Point abs = { pt.x + m_content.left, pt.y + m_content.top };
    if (!m_hot.Move(HitHot(abs))) return false;
    // 只失效内容区：悬停变化不该把标题栏和侧栏一起重画。
    m_shell->InvalidateContent();
    return false;    // 已经自己失效过了，不必让 Shell 再整窗失效
}

bool ClipsPage::OnMouseLeave()
{
    if (!m_hot.Leave()) return false;
    m_shell->InvalidateContent();
    return false;
}

bool ClipsPage::HandCursorAt(air::ui::Point pt)
{
    if (!m_visible) return false;
    air::ui::Point abs = { pt.x + m_content.left, pt.y + m_content.top };
    return HitHot(abs) != kHotNone;
}

// ============================================================
// 自绘热区
// ============================================================
int ClipsPage::PaginationHitAt(air::ui::Point absPt) const
{
    if (m_pageCount <= 1 || m_rcPager.right <= m_rcPager.left) return 0;
    if (!arecord::detail::Hit(m_rcPager, absPt)) return 0;
    // Canvas::PaginationHit 是 Canvas 成员；页面这里没有 Canvas，
    // 直接调 core 的同一个 PaginationHit（Canvas 只是它的转发器）。
    PaginationState st = m_pagerState;
    st.page = m_page;
    st.pageCount = m_pageCount;
    const Point pt{ absPt.x, absPt.y };
    const Rect rc{ m_rcPager.left, m_rcPager.top, m_rcPager.right, m_rcPager.bottom };
    return air::ui::PaginationHit(rc, st, Mx(), pt);
}

int ClipsPage::HitHot(air::ui::Point absPt) const
{
    for (int i = 0; i < 4; ++i)
        if (arecord::detail::Hit(m_rcChips[i], absPt)) return kHotChip + i;

    if (arecord::detail::Hit(m_rcAddBtn, absPt)) return kHotAddBtn;

    if (m_formOpen && !m_editingId && arecord::detail::Hit(m_rcFormClose, absPt))
        return kHotFormClose;

    // 详情面板三键 + 备注框：只在有选中条目、且几何已经算出来时有效
    if (m_selEntry >= 0 && !m_editingId && m_rcDetail.right > m_rcDetail.left &&
        m_rcDBtn[0].right > m_rcDBtn[0].left) {
        for (int i = 0; i < 3; ++i)
            if (arecord::detail::Hit(m_rcDBtn[i], absPt)) return kHotDBtn + i;
        const air::ui::Rect nb = DetailNoteBox(m_rcDetail);
        if (arecord::detail::Hit(nb, absPt)) return kHotNoteBox;
    }
    return kHotNone;
}

void ClipsPage::ActivateHot(int hotId)
{
    if (hotId >= kHotChip && hotId < kHotChip + 4) {
        const int f = hotId - kHotChip;
        // 点的就是当前筛选项：行集合不会变，重建只会白闪一次
        if (f == m_typeFilter) return;
        m_typeFilter = f;
        // 类型筛选在客户端本地做：只重建行模型，无需再 Request（避免 UI 阻塞）。
        ApplyEntries();
        m_shell->InvalidateContent();
        return;
    }
    if (hotId == kHotAddBtn)    { ToggleForm(true);  return; }
    if (hotId == kHotFormClose) { ToggleForm(false); return; }

    if (hotId >= kHotDBtn && hotId < kHotDBtn + 3) {
        if (m_selEntry >= 0) OnListOp(m_selEntry, hotId - kHotDBtn);
        return;
    }
    if (hotId == kHotNoteBox) {
        if (m_selEntry >= 0 && !m_editingId) OnListOp(m_selEntry, 1);
    }
}

// 指针在列表行内的位置 → 哪个操作钮被指着（几何与 onItemClicked 一致）
void ClipsPage::SyncHoverOp(int row, air::ui::Point ptInItem)
{
    int op = -1;
    if (row >= 0 && row < (int)m_rows.size() && !m_rows[row].header) {
        air::ui::Rect rc = m_list->ItemRect(row);
        air::ui::Rect rb[3];
        OpRects(rc.right - rc.left, rb);
        for (int i = 0; i < 3; ++i)
            if (arecord::detail::Hit(rb[i], ptInItem)) { op = i; break; }
    }
    if (op == m_hoverOp && row == m_hoverOpRow) return;

    const int oldRow = m_hoverOpRow;
    m_hoverOp    = op;
    m_hoverOpRow = (op >= 0) ? row : -1;
    if (oldRow >= 0 && oldRow != m_hoverOpRow) m_list->InvalidateItem(oldRow);
    if (m_hoverOpRow >= 0) m_list->InvalidateItem(m_hoverOpRow);
}

void ClipsPage::OnSetFocus()
{
    if (m_visible && m_search) m_search->Focus();
}

bool ClipsPage::OnCommand(int ctrlId, int code)
{
    // 搜索框文本变化（TextBox 统一发 EN_CHANGE）→「×」按钮显隐 + 文字区伸缩
    if (ctrlId == IDC_SEARCH_EDIT && code == EN_CHANGE)
        SyncSearchClearButton();

    // 过插件（F3 搜索防抖、保存按钮等由插件处理；
    // 列表选中/双击已由 ListBox 回调消费，不会到这里）
    m_app.Plugins().DispatchCommand(m_app, ctrlId, code);
    return false;
}

// ============================================================
// 备注编辑流
// ============================================================
void ClipsPage::ToggleForm(bool open)
{
    if (m_formOpen == open) return;
    if (open && m_editingId) return;   // 备注编辑态优先

    m_formOpen = open;
    Relayout();

    BatchDraw(false);
    SyncVisibility();
    BatchDraw(true);
    m_shell->InvalidateContent();
}

void ClipsPage::OpenForm()
{
    ApplyEntries();
    ToggleForm(true);
    if (m_manualEdit) m_manualEdit->Focus();
}

void ClipsPage::StartNoteEdit(long long id, const std::wstring& note)
{
    if (m_formOpen) ToggleForm(false);   // 表单卡让位

    m_editingId = id;
    Relayout();
    m_noteMulti->SetText(note);
    m_noteMulti->CaretToEnd();
    m_saveBtn->SetText(L"保存备注");
    SyncVisibility();
    m_noteMulti->Focus();
    m_shell->InvalidateContent();
}

void ClipsPage::CancelNoteEdit()
{
    if (!m_editingId) return;
    m_editingId = 0;
    m_saveBtn->SetText(L"保存记录");
    m_noteMulti->Clear();
    Relayout();
    SyncVisibility();
    m_shell->InvalidateContent();
}

void ClipsPage::SaveNoteEdit()
{
    if (!m_editingId) return;
    std::wstring note = m_noteMulti->Text();
    const std::wstring resp = m_app.Ipc().Request(
        L"NOTE\t" + std::to_wstring(m_editingId) +
        L"\t" + ipc::EscapeField(note));
    m_editingId = 0;
    m_saveBtn->SetText(L"保存记录");
    m_noteMulti->Clear();
    Relayout();
    SyncVisibility();
    m_app.RefreshData();
    if (resp.rfind(L"OK", 0) == 0)
        m_app.Toast(L"备注已保存", L"这条记录的备注已更新");
    else
        m_app.Toast(L"备注保存失败", L"服务未响应，请稍后重试", false);
}

void ClipsPage::SwitchNoteEditTarget(int newEntryIdx)
{
    if (!m_editingId) return;

    const std::vector<UiEntry>& entries = m_app.Entries();
    if (newEntryIdx < 0 || newEntryIdx >= (int)entries.size()) {
        CancelNoteEdit();
        return;
    }
    const UiEntry& ne = entries[newEntryIdx];
    if (ne.id == m_editingId) return;

    // 先落库原条目（按 id 查找），并同步本地缓存
    std::wstring cur = m_noteMulti->Text();
    for (UiEntry& e : m_app.EntriesMut()) {
        if (e.id == m_editingId) {
            if (cur != e.note) {
                const std::wstring resp = m_app.Ipc().Request(
                    L"NOTE\t" + std::to_wstring(e.id) +
                    L"\t" + ipc::EscapeField(cur));
                // 只有落库成功才改本地缓存，否则切回来会看到一条
                // 「看着存了、其实没存」的假备注。
                if (resp.rfind(L"OK", 0) == 0) e.note = cur;
                else m_app.Toast(L"备注保存失败",
                                 L"切换条目时未能写入上一条备注", false);
            }
            break;
        }
    }
    StartNoteEdit(ne.id, ne.note);
}

// ============================================================
// 条目操作
// ============================================================
void ClipsPage::OnListOp(int entryIdx, int op)
{
    const std::vector<UiEntry>& entries = m_app.Entries();
    if (entryIdx < 0 || entryIdx >= (int)entries.size()) return;
    const UiEntry& e = entries[entryIdx];

    switch (op) {
    case 0: {
        const std::wstring resp =
            m_app.Ipc().Request(L"COPY\t" + ipc::EscapeField(e.content));
        if (resp.rfind(L"OK", 0) == 0)
            m_app.Toast(L"已复制", L"内容已写入系统剪贴板");
        else
            m_app.Toast(L"复制失败", L"服务未响应，请稍后重试", false);
        break;
    }
    case 1:
        StartNoteEdit(e.id, e.note);
        break;
    case 2:
        if (ShowMessageBox(L"确定删除这条记录吗？删除后不可恢复。",
                           L"删除记录", MB_OKCANCEL | MB_ICONWARNING) == IDOK) {
            // 删除的正是正在编辑的条目 → 先退出编辑态
            if (m_editingId == e.id) CancelNoteEdit();
            const std::wstring resp =
                m_app.Ipc().Request(L"DEL\t" + std::to_wstring(e.id));
            m_selEntry = -1;
            m_app.RefreshData();
            if (resp.rfind(L"OK", 0) == 0)
                m_app.Toast(L"已删除", L"记录已从本地数据库移除");
            else
                m_app.Toast(L"删除失败", L"服务未响应，请稍后重试", false);
        }
        break;
    }
}

// 批量操作（第 3 项多选）：op 0=复制选中（一次 COPY，内容用 \n 拼接），
// op 1=删除选中（每条 DEL 一次请求，失败收集并提示）。选中条目以
// ListBox::SelectedItems() 的行下标指向 m_rows/entries。
void ClipsPage::OnListOpBulk(int op)
{
    const std::vector<UiEntry>& entries = m_app.Entries();
    if (!m_list) return;
    std::vector<long long> ids;
    std::vector<std::wstring> contents;
    for (int row : m_list->SelectedItems()) {
        if (row < 0 || row >= (int)m_rows.size()) continue;
        const size_t e = m_rows[(size_t)row].entry;
        if (e >= entries.size()) continue;
        ids.push_back(entries[e].id);
        contents.push_back(entries[e].content);
    }
    if (ids.empty()) return;
    const std::wstring n = std::to_wstring(ids.size());

    if (op == 0) {
        std::wstring joined;
        for (const auto& c : contents) {
            if (!joined.empty()) joined += L"\n";
            joined += c;
        }
        const std::wstring resp =
            m_app.Ipc().Request(L"COPY\t" + ipc::EscapeField(joined));
        if (resp.rfind(L"OK", 0) == 0)
            m_app.Toast(L"已复制 " + n + L" 条", L"内容已写入系统剪贴板");
        else
            m_app.Toast(L"复制失败", L"服务未响应，请稍后重试", false);
        return;
    }

    if (ShowMessageBox(L"确定删除这 " + n + L" 条记录吗？删除后不可恢复。",
                       L"删除记录", MB_OKCANCEL | MB_ICONWARNING) != IDOK)
        return;
    bool allOK = true;
    for (long long id : ids) {
        const std::wstring resp = m_app.Ipc().Request(L"DEL\t" + std::to_wstring(id));
        if (!(resp.rfind(L"OK", 0) == 0)) allOK = false;
    }
    m_selEntry = -1;
    m_app.RefreshData();
    if (allOK)
        m_app.Toast(L"已删除 " + n + L" 条", L"记录已从本地数据库移除");
    else
        m_app.Toast(L"部分删除失败", L"服务未响应，请稍后重试", false);
}

void ClipsPage::ShowItemMenu(air::ui::Point screenPt, int entryIdx)
{
    const std::vector<UiEntry>& entries = m_app.Entries();
    if (entryIdx < 0 || entryIdx >= (int)entries.size()) return;

    enum { CMD_COPY = 1, CMD_EDIT = 2, CMD_DEL = 3,
           CMD_COPY_MANY = 4, CMD_DEL_MANY = 5 };
    std::vector<MenuItem> items;
    const int selCount = m_list ? m_list->MultiSelectionCount() : 1;
    if (selCount > 1) {
        items.push_back({ CMD_COPY_MANY,
                          std::wstring(L"复制 ") + std::to_wstring(selCount) + L" 条" });
        items.push_back({ 0, L"", true, false });
        items.push_back({ CMD_DEL_MANY,
                          std::wstring(L"删除 ") + std::to_wstring(selCount) + L" 条记录" });
        items.push_back({ 0, L"", true, false });
    }
    items.push_back({ CMD_COPY, L"复制内容" });
    items.push_back({ CMD_EDIT,
                      entries[entryIdx].note.empty() ? L"添加备注"
                                                     : L"编辑备注" });
    items.push_back({ 0, L"", true, false });
    items.push_back({ CMD_DEL, L"删除记录" });

    int cmd = ShowPopupMenu(screenPt, items);

    switch (cmd) {
    case CMD_COPY:     OnListOp(entryIdx, 0); break;
    case CMD_COPY_MANY: OnListOpBulk(0); break;
    case CMD_DEL_MANY:  OnListOpBulk(1); break;
    case CMD_EDIT:      OnListOp(entryIdx, 1); break;
    case CMD_DEL:       OnListOp(entryIdx, 2); break;
    }
}
