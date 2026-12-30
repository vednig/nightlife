import CoreGraphics

/// Maps heights between the core's sheet, on which pages are stacked with their margins, and what a view shows.
/// Continuous, for Reflow: the pages' top and bottom margins are left out, so the text starts at 0 and runs
/// on over a page break. Otherwise the two are the same. All values are points at scale 1.
public struct SheetFlow: Equatable, Sendable {
    private let pageHeight: CGFloat, top: CGFloat, strip: CGFloat, pages: Int
    public let continuous: Bool
    public let height: CGFloat

    public init(_ list: DisplayList, continuous: Bool) {
        self.continuous = continuous
        let margins = list.page.margins
        pageHeight = CGFloat(max(list.page.h, 1)) / 1000
        top = CGFloat(margins?.top ?? list.page.margin) / 1000
        strip = max(pageHeight - top - CGFloat(margins?.bottom ?? list.page.margin) / 1000, 1)
        pages = max(list.pages, 1)
        height = continuous ? CGFloat(pages) * strip : CGFloat(list.sheetHeight) / 1000
    }

    /// Something in a margin is shown at the nearest edge of its page's text.
    public func shown(_ sheet: CGFloat) -> CGFloat {
        guard continuous else { return sheet }
        let page = clamped(sheet / pageHeight)
        return page * strip + min(max(sheet - page * pageHeight - top, 0), strip)
    }

    public func sheet(_ shown: CGFloat) -> CGFloat {
        guard continuous else { return shown }
        let page = clamped(shown / strip)
        return page * pageHeight + top + shown - page * strip
    }

    /// The pieces of a shown range that are drawn with one offset each: `shown = sheet - offset`.
    public func pieces(_ range: ClosedRange<CGFloat>) -> [(shown: ClosedRange<CGFloat>, offset: CGFloat)] {
        guard continuous else { return [(range, 0)] }
        let first = Int(clamped(range.lowerBound / strip)), last = Int(clamped(range.upperBound / strip))
        return (first...last).map { page in
            // The space before the text and after it belongs to the first and last piece.
            let from = page == 0 ? range.lowerBound : max(range.lowerBound, CGFloat(page) * strip)
            let to = page == pages - 1 ? range.upperBound : min(range.upperBound, CGFloat(page + 1) * strip)
            return (from...max(from, to), CGFloat(page) * (pageHeight - strip) + top)
        }
    }

    private func clamped(_ page: CGFloat) -> CGFloat { min(max(page.rounded(.down), 0), CGFloat(pages - 1)) }
}
