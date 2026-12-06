#pragma once

#include <FreeInkUI.h>

// Where fui::list() put each fully drawn row, for CatPose screens that paint extras into rows the list itself
// cannot draw (a cover beside the text, a progress bar under it). It replays list()'s own layout with the same
// themed props (syncListViewport / syncTabListViewport resolve them) over the same rect: row inset, the reserved
// scroll strip, section headings, and fui::measureListRow per row. Array windows and row providers both work
// (a provider is asked again for each row, as list() does).
// fn(index, item, rowRect, layout) runs for every row drawn in full; the walk stops at the first clipped row.
namespace catpose {

template <typename Fn>
void forEachDrawnRow(const freeink::ui::DrawTarget& target, const freeink::ui::ListProps& props,
                     const freeink::ui::Rect& rect, Fn&& fn) {
  namespace fui = freeink::ui;
  if ((!props.items && !props.rowProvider) || props.count == 0) return;
  const int rowH = props.rowHeight > 0 ? props.rowHeight : 36;
  const int rowGap = props.rowGap < 0 ? 0 : props.rowGap;
  const int rowInset = props.rowInset < 0 ? 0 : props.rowInset;
  const int scrollW = props.scrollIndicatorWidth < 0 ? 3 : props.scrollIndicatorWidth;
  const int scrollInset = props.scrollIndicatorInset < 0 ? 0 : props.scrollIndicatorInset;
  const bool overflows = props.count > fui::listVisibleRows(rect, static_cast<int16_t>(rowH),
                                                            static_cast<int16_t>(rowGap));
  int x = rect.x + rowInset;
  int w = rect.width - rowInset * 2;
  if (props.scrollIndicator && (overflows || props.nav != nullptr) && scrollW > 0 &&
      rowInset < scrollW + scrollInset + 2) {
    const int cut = scrollW + scrollInset + 2 - rowInset;
    w -= cut;
    if (props.scrollIndicatorSide == 1) x += cut;
  }
  const int headerH =
      props.headerRowHeight > 0 ? props.headerRowHeight : target.lineHeight(props.headerText.font) + 4;
  const int bottom = rect.y + rect.height;
  const int top = props.topIndex;
  int y = rect.y;
  for (int i = top; i < static_cast<int>(props.count); ++i) {
    if (y >= bottom || (!props.rowProvider && (i < props.itemsWindowFirst ||
                                               (props.itemsWindowCount > 0 &&
                                                i - props.itemsWindowFirst >= props.itemsWindowCount))))
      return;
    fui::ListItem scratch;
    if (props.rowProvider) props.rowProvider(props.rowProviderCtx, static_cast<uint16_t>(i), scratch);
    const fui::ListItem& item = props.rowProvider ? scratch : props.items[i - props.itemsWindowFirst];
    if (item.isHeader) {
      const int pad = i != top ? props.sectionGap : 0;
      if (y + pad + headerH > bottom) return;
      y += pad + headerH + rowGap;
      continue;
    }
    const fui::ListRowLayout layout =
        fui::measureListRow(target, nullptr, static_cast<int16_t>(w), props, item);
    const bool heading = item.sectionHeading != nullptr && item.sectionHeading[0] != '\0';
    const int sectionPad = heading && i != top ? props.sectionGap : 0;
    const int sectionH = heading ? sectionPad + headerH + rowGap : 0;
    if (y + sectionH + layout.height > bottom) return;  // clipped trailing row
    y += sectionH;
    fn(i, item, fui::Rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w), layout.height},
       layout);
    y += layout.height + rowGap;
  }
}

}  // namespace catpose
