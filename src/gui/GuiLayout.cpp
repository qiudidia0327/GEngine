#include "gui/GuiSystem.h"

#include <algorithm>
#include <cmath>

namespace ge::gui {

namespace {

constexpr int kMaxLayoutDepth = 128;

GuiRect ComputeAnchoredRect(const UIRect& rect, const GuiRect& parent) {
    const bool stretchX = std::fabs(rect.anchorMax.x - rect.anchorMin.x) > 1.0e-5f;
    const bool stretchY = std::fabs(rect.anchorMax.y - rect.anchorMin.y) > 1.0e-5f;
    const float ax0 = parent.x + rect.anchorMin.x * parent.w;
    const float ax1 = parent.x + rect.anchorMax.x * parent.w;
    const float ay0 = parent.y + rect.anchorMin.y * parent.h;
    const float ay1 = parent.y + rect.anchorMax.y * parent.h;

    float w = stretchX ? (ax1 - ax0 + rect.size.x) : rect.size.x;
    float h = stretchY ? (ay1 - ay0 + rect.size.y) : rect.size.y;
    const float maxW = std::max(rect.minSize.x, rect.maxSize.x);
    const float maxH = std::max(rect.minSize.y, rect.maxSize.y);
    w = std::clamp(w, std::max(0.0f, rect.minSize.x), maxW);
    h = std::clamp(h, std::max(0.0f, rect.minSize.y), maxH);

    const float x = stretchX ? (ax0 + rect.pos.x) : (ax0 + rect.pos.x - rect.pivot.x * w);
    const float y = stretchY ? (ay0 + rect.pos.y) : (ay0 + rect.pos.y - rect.pivot.y * h);
    return GuiRect{x, y, w, h};
}

Vec2 PreferredSize(const GuiSystem& sys, Entity entity) {
    Vec2 size{0.0f, 0.0f};
    if (const UIRect* rect = sys.Ecs().Get<UIRect>(entity)) {
        size = rect->size;
        if (const UIText* text = sys.Ecs().Get<UIText>(entity)) {
            const UIStyle* style = sys.Ecs().Get<UIStyle>(entity);
            const float fs = text->fontSize > 0.0f
                                 ? text->fontSize
                                 : (style != nullptr ? style->fontSize : sys.Theme().fontSize);
            if (size.x <= 0.0f) size.x = sys.MeasureText(text->text, fs) + text->paddingX * 2.0f;
            if (size.y <= 0.0f) size.y = fs * 1.5f + text->paddingY * 2.0f;
        }
        const float maxW = std::max(rect->minSize.x, rect->maxSize.x);
        const float maxH = std::max(rect->minSize.y, rect->maxSize.y);
        size.x = std::clamp(size.x, std::max(0.0f, rect->minSize.x), maxW);
        size.y = std::clamp(size.y, std::max(0.0f, rect->minSize.y), maxH);
    }
    return size;
}

void OffsetSubtree(GuiSystem& sys, Entity entity, float dx, float dy, int depth) {
    if (depth > kMaxLayoutDepth || !sys.Ecs().IsAlive(entity)) return;
    if (UIRect* rect = sys.Ecs().Get<UIRect>(entity)) {
        rect->computed.x += dx;
        rect->computed.y += dy;
    }
    const UIHierarchy* h = sys.Ecs().Get<UIHierarchy>(entity);
    if (h == nullptr) return;
    const std::vector<Entity> children = h->children;
    for (Entity child : children) OffsetSubtree(sys, child, dx, dy, depth + 1);
}

} // namespace

std::vector<Entity> GuiSystem::SortedChildren(Entity entity) const {
    std::vector<Entity> out;
    const UIHierarchy* h = m_world.Get<UIHierarchy>(entity);
    if (h == nullptr) return out;
    for (Entity child : h->children) {
        if (!m_world.IsAlive(child)) continue;
        if (!m_world.Has<UIRect>(child)) continue;
        out.push_back(child);
    }
    std::sort(out.begin(), out.end(), [&](Entity a, Entity b) {
        const UIHierarchy* ha = m_world.Get<UIHierarchy>(a);
        const UIHierarchy* hb = m_world.Get<UIHierarchy>(b);
        const int oa = ha != nullptr ? ha->order : 0;
        const int ob = hb != nullptr ? hb->order : 0;
        if (oa != ob) return oa < ob;
        return a.index < b.index;
    });
    return out;
}

void GuiSystem::RunLayoutSystem(float dt) {
    (void)dt;
    if (!m_initialized) return;
    const GuiRect viewport{0.0f, 0.0f, static_cast<float>(m_viewportWidth),
                           static_cast<float>(std::max(1, m_viewportHeight))};
    const std::vector<Entity> roots = RootEntities();

    std::function<void(Entity, const GuiRect*, const GuiRect&, int, bool)> layoutNode;
    layoutNode = [&](Entity entity, const GuiRect* forcedRect, const GuiRect& parentContent,
                     int depth, bool parentVisible) {
        if (depth > kMaxLayoutDepth || !m_world.IsAlive(entity)) return;
        UIRect* rect = m_world.Get<UIRect>(entity);
        if (rect == nullptr) return;
        UIStyle* style = m_world.Get<UIStyle>(entity);
        UIInteraction* interaction = m_world.Get<UIInteraction>(entity);
        UILayout* layout = m_world.Get<UILayout>(entity);
        UIScrollView* scroll = m_world.Get<UIScrollView>(entity);

        if (forcedRect != nullptr) {
            rect->computed = *forcedRect;
        } else {
            rect->computed = ComputeAnchoredRect(*rect, parentContent);
        }
        const bool visible = parentVisible && (style == nullptr || style->visible);
        if (interaction != nullptr) interaction->visibleInTree = visible;

        GuiPadding pad;
        if (layout != nullptr) pad = layout->padding;
        const GuiRect inner{rect->computed.x + pad.left, rect->computed.y + pad.top,
                            std::max(0.0f, rect->computed.w - pad.Horizontal()),
                            std::max(0.0f, rect->computed.h - pad.Vertical())};

        // Drop dead references from the stored child list.
        if (UIHierarchy* h = m_world.Get<UIHierarchy>(entity)) {
            h->children.erase(
                std::remove_if(h->children.begin(), h->children.end(),
                               [&](Entity c) { return !m_world.IsAlive(c); }),
                h->children.end());
        }
        const std::vector<Entity> children = SortedChildren(entity);
        std::vector<Entity> flowChildren;
        std::vector<Entity> absoluteChildren;
        for (Entity child : children) {
            const UILayoutItem* item = m_world.Get<UILayoutItem>(child);
            if (item != nullptr && item->absolute) {
                absoluteChildren.push_back(child);
            } else {
                flowChildren.push_back(child);
            }
        }

        if (layout != nullptr && layout->kind != UILayout::Kind::None && !flowChildren.empty()) {
            const float gap = std::max(0.0f, layout->gap);
            if (layout->kind == UILayout::Kind::Row) {
                const size_t n = flowChildren.size();
                std::vector<Vec2> desired(n);
                float total = 0.0f;
                float growSum = 0.0f;
                for (size_t i = 0; i < n; ++i) {
                    desired[i] = PreferredSize(*this, flowChildren[i]);
                    total += desired[i].x;
                    if (const UILayoutItem* item = m_world.Get<UILayoutItem>(flowChildren[i])) {
                        growSum += std::max(0.0f, item->grow);
                    }
                }
                total += gap * static_cast<float>(n - 1);
                const float extra = inner.w - total;
                if (extra > 0.0f && growSum > 0.0f) {
                    for (size_t i = 0; i < n; ++i) {
                        if (const UILayoutItem* item = m_world.Get<UILayoutItem>(flowChildren[i])) {
                            desired[i].x += extra * std::max(0.0f, item->grow) / growSum;
                        }
                    }
                }
                float cursor = inner.x;
                if (extra > 0.0f) {
                    if (layout->mainAlign == UILayout::Align::Center) cursor += extra * 0.5f;
                    else if (layout->mainAlign == UILayout::Align::End) cursor += extra;
                }
                for (size_t i = 0; i < n; ++i) {
                    float cy = inner.y;
                    float ch = desired[i].y;
                    if (layout->crossAlign == UILayout::Align::Stretch) {
                        cy = inner.y;
                        ch = inner.h;
                    } else if (layout->crossAlign == UILayout::Align::Center) {
                        cy = inner.y + (inner.h - ch) * 0.5f;
                    } else if (layout->crossAlign == UILayout::Align::End) {
                        cy = inner.y + inner.h - ch;
                    }
                    GuiRect childRect{cursor, cy, desired[i].x, ch};
                    layoutNode(flowChildren[i], &childRect, inner, depth + 1, visible);
                    cursor += desired[i].x + gap;
                }
            } else if (layout->kind == UILayout::Kind::Column) {
                const size_t n = flowChildren.size();
                std::vector<Vec2> desired(n);
                float total = 0.0f;
                float growSum = 0.0f;
                for (size_t i = 0; i < n; ++i) {
                    desired[i] = PreferredSize(*this, flowChildren[i]);
                    total += desired[i].y;
                    if (const UILayoutItem* item = m_world.Get<UILayoutItem>(flowChildren[i])) {
                        growSum += std::max(0.0f, item->grow);
                    }
                }
                total += gap * static_cast<float>(n - 1);
                const float extra = inner.h - total;
                if (extra > 0.0f && growSum > 0.0f) {
                    for (size_t i = 0; i < n; ++i) {
                        if (const UILayoutItem* item = m_world.Get<UILayoutItem>(flowChildren[i])) {
                            desired[i].y += extra * std::max(0.0f, item->grow) / growSum;
                        }
                    }
                }
                float cursor = inner.y;
                if (extra > 0.0f) {
                    if (layout->mainAlign == UILayout::Align::Center) cursor += extra * 0.5f;
                    else if (layout->mainAlign == UILayout::Align::End) cursor += extra;
                }
                for (size_t i = 0; i < n; ++i) {
                    float cx = inner.x;
                    float cw = desired[i].x;
                    if (layout->crossAlign == UILayout::Align::Stretch) {
                        cx = inner.x;
                        cw = inner.w;
                    } else if (layout->crossAlign == UILayout::Align::Center) {
                        cx = inner.x + (inner.w - cw) * 0.5f;
                    } else if (layout->crossAlign == UILayout::Align::End) {
                        cx = inner.x + inner.w - cw;
                    }
                    GuiRect childRect{cx, cursor, cw, desired[i].y};
                    layoutNode(flowChildren[i], &childRect, inner, depth + 1, visible);
                    cursor += desired[i].y + gap;
                }
            } else if (layout->kind == UILayout::Kind::Grid) {
                const int cols = std::max(1, layout->columns);
                const float cellW = std::max(
                    0.0f, (inner.w - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols));
                const size_t n = flowChildren.size();
                const int rows = static_cast<int>((n + static_cast<size_t>(cols) - 1) /
                                                  static_cast<size_t>(cols));
                std::vector<float> rowHeights(static_cast<size_t>(std::max(0, rows)), 0.0f);
                for (size_t i = 0; i < n; ++i) {
                    const int row = static_cast<int>(i) / cols;
                    rowHeights[static_cast<size_t>(row)] =
                        std::max(rowHeights[static_cast<size_t>(row)],
                                 PreferredSize(*this, flowChildren[i]).y);
                }
                float totalH = gap * static_cast<float>(std::max(0, rows - 1));
                for (float rh : rowHeights) totalH += rh;
                const float extraH = inner.h - totalH;
                float cursorY = inner.y;
                if (extraH > 0.0f) {
                    if (layout->mainAlign == UILayout::Align::Center) cursorY += extraH * 0.5f;
                    else if (layout->mainAlign == UILayout::Align::End) cursorY += extraH;
                }
                for (int row = 0; row < rows; ++row) {
                    const float rowH = rowHeights[static_cast<size_t>(row)];
                    for (int col = 0; col < cols; ++col) {
                        const size_t index =
                            static_cast<size_t>(row) * static_cast<size_t>(cols) +
                            static_cast<size_t>(col);
                        if (index >= n) break;
                        const float cx = inner.x + static_cast<float>(col) * (cellW + gap);
                        GuiRect childRect{cx, cursorY, cellW, rowH};
                        layoutNode(flowChildren[index], &childRect, inner, depth + 1, visible);
                    }
                    cursorY += rowH + gap;
                }
            }
        } else {
            for (Entity child : flowChildren) {
                layoutNode(child, nullptr, inner, depth + 1, visible);
            }
        }
        for (Entity child : absoluteChildren) {
            layoutNode(child, nullptr, inner, depth + 1, visible);
        }

        if (scroll != nullptr) {
            float maxRight = 0.0f;
            float maxBottom = 0.0f;
            for (Entity child : children) {
                const UIRect* cr = m_world.Get<UIRect>(child);
                if (cr == nullptr) continue;
                maxRight = std::max(maxRight, cr->computed.Right() - inner.x);
                maxBottom = std::max(maxBottom, cr->computed.Bottom() - inner.y);
            }
            const Vec2 measured{scroll->contentSize.x > 0.0f ? scroll->contentSize.x : maxRight,
                                scroll->contentSize.y > 0.0f ? scroll->contentSize.y : maxBottom};
            scroll->measuredContent = measured;
            const float maxScrollX = scroll->horizontal ? std::max(0.0f, measured.x - inner.w) : 0.0f;
            const float maxScrollY = scroll->vertical ? std::max(0.0f, measured.y - inner.h) : 0.0f;
            scroll->scroll.x = std::clamp(scroll->scroll.x, 0.0f, maxScrollX);
            scroll->scroll.y = std::clamp(scroll->scroll.y, 0.0f, maxScrollY);
            if (scroll->scroll.x != 0.0f || scroll->scroll.y != 0.0f) {
                const float dx = -scroll->scroll.x;
                const float dy = -scroll->scroll.y;
                for (Entity child : children) OffsetSubtree(*this, child, dx, dy, depth + 1);
            }
        }
    };

    for (Entity root : roots) {
        layoutNode(root, nullptr, viewport, 0, true);
    }
    m_dirty = false;
}

} // namespace ge::gui