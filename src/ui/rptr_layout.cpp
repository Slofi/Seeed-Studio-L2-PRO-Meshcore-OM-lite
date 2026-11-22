// SPDX-License-Identifier: MIT
#include "ui/rptr_layout.h"

#include <string.h>

// EST-374: the map picker's canvas origin and centre are the Map chrome's own numbers, so the
// picker cannot point anywhere the Map tab's cross does not. EST-393: it draws that same cross.
#include "ui/map_chrome.h"

namespace om {
namespace ui {

namespace {

Rect between(int16_t top, int16_t bottom, const Layout& L) {
  return Rect{0, top, L.width, (int16_t)(bottom - top)};
}

}  // namespace

RptrListLayout rptrListLayoutFor(const Layout& L) {
  RptrListLayout r;
  const int16_t top = L.status.bottom();
  r.head = Rect{0, top, L.width, kRptrHeadH};
  // EST-S517-size: the Scan chip fills its 30 px header row, so the drawn key IS the finger target
  // (it was 58 x 18 inside a 26 px row and could not grow without leaving the row).
  r.scan = Rect{(int16_t)(L.width - 8 - 58), top, 58, kRptrHeadH};
  r.list = Rect{0, (int16_t)(top + kRptrHeadH), L.width,
                (int16_t)(L.tabbar.y - top - kRptrHeadH)};
  r.empty = r.list;
  r.visibleRows = r.list.h / kRptrRowH;
  return r;
}

RptrRow rptrListRow(const RptrListLayout& r, int index, int scroll) {
  RptrRow row;
  row.y = (int16_t)(r.list.y + index * kRptrRowH - scroll);
  row.h = kRptrRowH;
  return row;
}

int rptrListRowAt(const RptrListLayout& r, int count, int scroll, int x, int y) {
  if (!r.list.contains(x, y)) return -1;
  for (int i = 0; i < count; ++i) {
    const RptrRow row = rptrListRow(r, i, scroll);
    const Rect rr{r.list.x, row.y, r.list.w, row.h};
    const Rect visible = rr.intersect(r.list);
    if (!visible.empty() && visible.contains(x, y)) return i;
  }
  return -1;
}

RptrHitResult rptrListHitAt(const RptrListLayout& r, int count, int scroll, int x, int y) {
  RptrHitResult out;
  if (r.scan.contains(x, y)) {
    out.kind = RptrHit::Scan;
    return out;
  }
  const int row = rptrListRowAt(r, count, scroll, x, y);
  if (row >= 0) {
    out.kind = RptrHit::ListRow;
    out.row = row;
  }
  return out;
}

// ---------------------------------------------------------------------------------------- one page
RptrPageLayout rptrPageLayoutFor(const Layout& L, bool hasCard, bool hasBanner, bool hasApply,
                                 bool big, bool console) {
  RptrPageLayout a;
  const int16_t top = L.status.bottom();
  a.back = Rect{8, (int16_t)(top + 3), kRptrBackW, 20};
  // EST-S517-size: Back is DRAWN 62 x 20 in the fixed header band; its finger target is kTapMin tall
  // and centred in that band, so it never reaches into the status bar above or a body row below (the
  // body starts at top + kRptrPageHeadH + 1, below this target's floor).
  a.backTap = tapRectAround(a.back, Rect{0, top, L.width, kRptrPageHeadH});
  // EST-363: one band per line of the header. The title used to share its band with the subtitle, so
  // the subtitle was drawn over the bottom half of the title (the 20:08 screenshot).
  a.title = Rect{(int16_t)(a.back.right() + 8), top, (int16_t)(L.width - a.back.right() - 14),
                 kRptrTitleH};
  a.sub = Rect{a.title.x, (int16_t)(top + kRptrTitleH), a.title.w, kRptrSubH};
  // EST-366 (rule 2): "the card scrolls with the page". The viewport starts directly under the fixed
  // header and runs to the Apply / Log in / console controls (or the tab bar). The card, the banner
  // and the rows are CONTENT: their y below is the scroll==0 position, and the draw/tap both subtract
  // the scroll. The card used to be reserved above the body, which is why the settings had so little
  // room. Nothing here changes the old EST-364 guarantee that the refresh gutter is outside the two
  // value columns.
  int16_t contentY = (int16_t)(top + kRptrPageHeadH + 1);
  if (console) contentY = (int16_t)(top + kRptrPageHeadH + 1);
  if (hasCard) {
    a.card = Rect{8, contentY, (int16_t)(L.width - 16), kRptrCardH};
    a.cardColW = (int16_t)((a.card.w - 16 - kRptrCardGutter) / 2);
    const int16_t iconX = (int16_t)(a.card.right() - 8 - kRptrRefreshIcon);
    a.refresh = Rect{iconX, (int16_t)(a.card.y + 2), kRptrRefreshIcon, kRptrRefreshIcon};
    const int16_t tapX = (int16_t)(a.card.right() - 2 - kRptrRefreshTap);
    const int16_t tapY = (int16_t)(a.card.y + (kRptrCardH - kRptrRefreshTap) / 2);
    a.refreshTap = Rect{tapX, tapY, kRptrRefreshTap, kRptrRefreshTap};
    contentY = (int16_t)(a.card.bottom() + 3);
  }
  if (hasBanner) {
    a.banner = Rect{8, contentY, (int16_t)(L.width - 16), kRptrBannerH};
    // EST-S517-size: the banner is kTapMin tall and the key is drawn as tall as it, so the key's
    // drawn rect IS its 70 x 30 target (18 px was the old key and it had no room to grow inside 22).
    a.bannerButton = Rect{(int16_t)(a.banner.right() - 76), a.banner.y, 70, kRptrBannerH};
    contentY = (int16_t)(a.banner.bottom() + 2);
  }
  a.rowsY = contentY;
  // The bottom: the one Apply button (or the big Log in button) above the tab bar; the console's
  // input line takes the Apply slot instead.
  int16_t bodyBottom = L.tabbar.y;
  if (hasApply) {
    a.apply = Rect{8, (int16_t)(L.tabbar.y - kRptrApplyH - 3), (int16_t)(L.width - 16),
                   kRptrApplyH};
    bodyBottom = (int16_t)(a.apply.y - kRptrApplyGap);
  } else if (big) {
    a.big = Rect{8, (int16_t)(L.tabbar.y - kRptrBigH - kRptrBigGap), (int16_t)(L.width - 16),
                 kRptrBigH};
    bodyBottom = (int16_t)(a.big.y - kRptrBigGap);
  } else if (console) {
    a.send = Rect{(int16_t)(L.width - 8 - 50), (int16_t)(L.tabbar.y - 36), 50, 28};
    a.input = Rect{8, (int16_t)(L.tabbar.y - 36), (int16_t)(L.width - 16 - 50 - 6), 28};
    // EST-S517-size: the two console controls are DRAWN 28 px tall; their finger targets are
    // kTapMin, one pixel further up, still above the tab bar and clear of the body's floor.
    a.inputTap = tapRectAround(a.input, Rect{0, (int16_t)(a.input.y - 2), L.width, kTapMin});
    a.sendTap = tapRectAround(a.send, Rect{0, (int16_t)(a.send.y - 2), L.width, kTapMin});
    bodyBottom = (int16_t)(a.input.y - 3);
  }
  a.body = between((int16_t)(top + kRptrPageHeadH + 1), bodyBottom, L);
  // The number of whole 30 px rows that can be seen fully below the card/banner at scroll 0. The body
  // itself stays the full viewport (it is the clip rect); rows reach it by scrolling.
  const int16_t below = (int16_t)(a.body.bottom() - a.rowsY);
  a.visibleRows = below > 0 ? below / kRptrPageRowH : 0;
  return a;
}

int rptrPageMaxScroll(const RptrPageLayout& a, int rowCount) {
  // The content is the card + banner + the rows; the viewport is a.body. The gap above row 0 counts.
  const int total = (a.rowsY - a.body.y) + rowCount * (int)kRptrPageRowH;
  return total > a.body.h ? total - (int)a.body.h : 0;
}

// EST-367: the card's cells. Three 14 px row bands inside a 44 px card, so the padding is 1 px at the
// TOP and 1 px at the BOTTOM; both texts are middle-datum, which is why the first row can no longer
// draw over the card's top line.
RptrCardCell rptrCardCellAt(const RptrPageLayout& a, int col, int row) {
  RptrCardCell c;
  if (a.card.empty() || col < 0 || col > 1 || row < 0 || row > 2) return c;
  c.x = (int16_t)(a.card.x + kRptrCardPadX + col * a.cardColW);
  c.valueRight = (int16_t)(c.x + a.cardColW - kRptrCardValuePad);
  c.cy = (int16_t)(a.card.y + kRptrCardPad + row * kRptrCardRowH + kRptrCardRowH / 2);
  return c;
}

RptrRowRects rptrPageRowRects(const RptrPageLayout& a, const rptr::UiRow& row, int index,
                              int scroll) {
  RptrRowRects out;
  // Row 0 begins below the card and the banner (a.rowsY); the whole column moves with `scroll`.
  const int16_t y = (int16_t)(a.rowsY + index * kRptrPageRowH - scroll);
  out.body = Rect{0, y, a.body.w, kRptrPageRowH};
  const int16_t pad = 6;
  // EST-S517-size: the 36 px row re-centres its two 15 px text lines and its 16 px box; the 24 px
  // keys sit at (36 - 24) / 2 = 6.
  const int16_t textTop = (int16_t)(y + (kRptrPageRowH - 30) / 2);
  const int16_t keyTop = (int16_t)(y + (kRptrPageRowH - kRptrKeyH) / 2);
  const bool keys = row.stepKeys;
  if (keys) {
    out.keyB = Rect{(int16_t)(a.body.w - pad - kRptrKeyW), keyTop, kRptrKeyW, kRptrKeyH};
    out.keyA = Rect{(int16_t)(out.keyB.x - 2 - kRptrKeyW), keyTop, kRptrKeyW, kRptrKeyH};
  } else if (row.arrow || row.key[0]) {
    out.keyA = Rect{(int16_t)(a.body.w - pad - kRptrKeyW), keyTop, kRptrKeyW, kRptrKeyH};
  }
  // EST-S517-size: the keys' finger targets are kTapMin square, split at the midpoint between the
  // two drawn keys (they are 2 px apart), so both grow and neither takes the other's pixels.
  const Rect rowBand{0, y, a.body.w, kRptrPageRowH};
  if (keys) {
    const int16_t mid = (int16_t)((out.keyA.right() + out.keyB.x) / 2);
    out.keyATap = tapRectAround(out.keyA, rowBand, -32768, mid);
    out.keyBTap = tapRectAround(out.keyB, rowBand, mid);
  } else if (row.arrow || row.key[0]) {
    out.keyATap = tapRectAround(out.keyA, rowBand);
  }
  const int16_t textRight = keys ? out.keyA.x : ((row.arrow || row.key[0]) ? out.keyA.x
                                                                           : (int16_t)(a.body.w - 8));
  const int16_t boxX = 10;
  out.box = Rect{boxX, (int16_t)(y + (kRptrPageRowH - 16) / 2), 16, 16};
  const bool checkbox = row.act == rptr::Act::RegionToggle || row.act == rptr::Act::Toggle;
  const int16_t textX = checkbox ? (int16_t)(boxX + 22) : 10;
  out.label = Rect{textX, (int16_t)(textTop + 1), (int16_t)(textRight - textX - 4), 15};
  out.value = Rect{textX, (int16_t)(textTop + 15), (int16_t)(textRight - textX - 4), 15};
  return out;
}

RptrHitResult rptrPageHitAt(const RptrPageLayout& a, const rptr::ScreenOut& screen, int scroll,
                            int x, int y) {
  RptrHitResult out;
  if (a.backTap.contains(x, y)) {
    out.kind = RptrHit::Back;
    return out;
  }
  // EST-366 (rule 2): the refresh icon and the banner button scroll with the column, so their finger
  // EST-366 (rule 2): the refresh icon and the banner button scroll with the column, so their finger
  // targets move by -scroll too and only exist while their visible part is inside the viewport.
  // EST-399: both go through rptrPageScrolledRect(), the same helper the pressed look uses, so the
  // rectangle that answers a tap and the rectangle that lights up are one calculation.
  if (!a.refreshTap.empty()) {
    const Rect vis = rptrPageScrolledRect(a.refreshTap, scroll, a.body);
    if (!vis.empty() && vis.contains(x, y)) {
      out.kind = RptrHit::Refresh;
      return out;
    }
  }
  if (!a.bannerButton.empty()) {
    const Rect vis = rptrPageScrolledRect(a.bannerButton, scroll, a.body);
    if (!vis.empty() && vis.contains(x, y)) {
      out.kind = RptrHit::BannerButton;
      return out;
    }
  }
  if (!a.apply.empty() && a.apply.contains(x, y)) {
    out.kind = RptrHit::Apply;
    return out;
  }
  if (!a.big.empty() && a.big.contains(x, y)) {
    out.kind = RptrHit::BigButton;
    return out;
  }
  if (!a.inputTap.empty() && a.inputTap.contains(x, y)) {
    out.kind = RptrHit::Input;
    return out;
  }
  if (!a.sendTap.empty() && a.sendTap.contains(x, y)) {
    out.kind = RptrHit::Send;
    return out;
  }
  if (!a.body.contains(x, y)) return out;
  for (int i = 0; i < screen.count; ++i) {
    const rptr::UiRow& row = screen.rows[i];
    const RptrRowRects r = rptrPageRowRects(a, row, i, scroll);
    const Rect visible = r.body.intersect(a.body);
    if (visible.empty() || !visible.contains(x, y)) continue;
    out.row = i;
    if (row.stepKeys && r.keyATap.contains(x, y)) {
      out.kind = RptrHit::RowMinus;
    } else if (row.stepKeys && r.keyBTap.contains(x, y)) {
      out.kind = RptrHit::RowPlus;
    } else if ((row.arrow || row.key[0]) && r.keyATap.contains(x, y)) {
      out.kind = RptrHit::RowKey;
    } else {
      out.kind = RptrHit::RowBody;
    }
    return out;
  }
  return out;
}

// ---------------------------------------------------------------------------------- the map picker
RptrMapPickLayout rptrMapPickLayoutFor(const Layout& L, bool apply) {
  RptrMapPickLayout m;
  // EST-374: exactly map.cpp's canvas, which now runs from the status bar's bottom row to the screen
  // floor, and the cross sits on the chrome's own centre point (ui/map_chrome.h) so the picker,
  // the Map tab's cross and the projection can never disagree.
  // EST-393 (Filip 2026-11-11 16:38): the banner is placed from the SCREEN FLOOR, not from the tab
  // bar: since EST-374 the canvas runs to y 240, so its old bottom (L.tabbar.y) hovered 25 px above
  // the bottom edge. Coordinates and both keys hang off m.panel, so their drawing and their hit
  // rectangles move with it. The cross is the Map's own 7x7 box, not a second mark.
  m.map = Rect{0, kMapCanvasTop, kMapCanvasW, kMapCanvasH};
  const int16_t top = L.status.bottom();
  m.back = Rect{8, (int16_t)(top + 3), kRptrBackW, 20};
  m.backTap = tapRectAround(m.back, Rect{0, top, L.width, kRptrPageHeadH});
  // EST-394 (Claude's EST-393 preview check): the zoom label sat on the back key's own line, hard
  // against its right edge, so the wide "Cancel" of the Settings picker left it cramped. It now sits
  // UNDER the key, left-aligned to it, with a 6 px gap: no label width can reach the button.
  m.hint = Rect{8, (int16_t)(m.back.y + m.back.h + 6), 60, 14};
  // EST-S517-size: the 24 x 24 zoom keys keep their size but get 30 x 30 targets. The second key moves
  // from top + 58 to top + 62 so the two centred targets (48..78 and 80..110) never overlap.
  m.zoomIn = Rect{(int16_t)(L.width - 8 - 24), (int16_t)(top + 30), 24, 24};
  m.zoomOut = Rect{(int16_t)(L.width - 8 - 24), (int16_t)(top + 62), 24, 24};
  m.zoomInTap = tapRectAround(m.zoomIn, m.map);
  m.zoomOutTap = tapRectAround(m.zoomOut, m.map);
  m.panel = Rect{0, (int16_t)(L.height - kRptrPickPanelH), L.width, kRptrPickPanelH};
  m.coords = Rect{8, (int16_t)(m.panel.y + 3), (int16_t)(L.width - 16), 18};
  m.useGps = Rect{8, (int16_t)(m.panel.y + 20), 154, 20};
  if (apply) m.apply = Rect{(int16_t)(L.width - 8 - 150), (int16_t)(m.panel.y + 20), 150, 20};
  // EST-S517-size: both keys are DRAWN 20 px tall and get a kTapMin target, moved up inside the
  // panel's own band (the screen floor leaves no room below them). They meet exactly at x 162.
  m.useGpsTap = tapRectAround(m.useGps, m.panel);
  if (apply) m.applyTap = tapRectAround(m.apply, m.panel);
  m.cross = mapCentreCrossAt(kMapCentreX, kMapCentreY);
  // EST-400: the empty state's own band. It used to be a literal {8, 60, 304, 100} in map_pick.cpp,
  // i.e. the L2's width and centre baked into a file both devices' pickers draw. Now it is inside the
  // picker's map area with the Map chrome's own margin, so the screen size stays a parameter.
  m.empty = Rect{(int16_t)(m.map.x + kMapMargin),
                 (int16_t)(m.map.y + (m.map.h - kMapPickEmptyH) / 2),
                 (int16_t)(m.map.w - 2 * kMapMargin), kMapPickEmptyH};
  return m;
}

RptrMapPickHit rptrMapPickHitAt(const RptrMapPickLayout& m, int x, int y) {
  if (m.backTap.contains(x, y)) return RptrMapPickHit::Back;
  if (m.zoomInTap.contains(x, y)) return RptrMapPickHit::ZoomIn;
  if (m.zoomOutTap.contains(x, y)) return RptrMapPickHit::ZoomOut;
  if (m.useGpsTap.contains(x, y)) return RptrMapPickHit::UseGps;
  if (!m.applyTap.empty() && m.applyTap.contains(x, y)) return RptrMapPickHit::Apply;
  if (m.map.contains(x, y)) return RptrMapPickHit::Map;
  return RptrMapPickHit::None;
}

// ------------------------------------------------------------------------------------- the pop-up
RptrModalLayout rptrModalLayoutFor(const Layout& L, const char* verb) {
  (void)verb;
  RptrModalLayout m;
  const int16_t w = kRptrModalW < L.width - 16 ? kRptrModalW : (int16_t)(L.width - 16);
  const int16_t h = kRptrModalH;
  m.box = Rect{(int16_t)((L.width - w) / 2), (int16_t)((L.height - h) / 2), w, h};
  m.text = Rect{(int16_t)(m.box.x + 10), (int16_t)(m.box.y + 10), (int16_t)(w - 20),
                (int16_t)(h - 52)};
  const int16_t bw = 96;
  const int16_t bh = 26;
  m.cancel = Rect{(int16_t)(m.box.x + 14), (int16_t)(m.box.bottom() - bh - 10), bw, bh};
  m.confirm = Rect{(int16_t)(m.box.right() - 14 - bw), (int16_t)(m.box.bottom() - bh - 10), bw, bh};
  // EST-S517-size: the 26 px pop-up keys get kTapMin targets, centred and still inside the box.
  m.cancelTap = tapRectAround(m.cancel, m.box);
  m.confirmTap = tapRectAround(m.confirm, m.box);
  return m;
}

RptrModalHit rptrModalHitAt(const RptrModalLayout& m, int x, int y) {
  if (m.cancelTap.contains(x, y)) return RptrModalHit::Cancel;
  if (m.confirmTap.contains(x, y)) return RptrModalHit::Confirm;
  // A tap outside the box cancels the confirmation and spends the gesture (Filip's rule).
  return RptrModalHit::Outside;
}

}  // namespace ui
}  // namespace om
