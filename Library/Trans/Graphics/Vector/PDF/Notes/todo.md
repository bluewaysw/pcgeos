# Missing PDF features

## ImpEx integration

- Add an ImpEx export adapter with Trans* entry points, format information,
  transfer VM GString loading, file/stream output, page setup and cleanup.
  Reuse the existing printer backend under Trans.

## Text

- Add DBCS text decoding and PDF character mappings.
- Add full TrueType font embedding with permission checks and Unicode maps.
  Mapped standard Nimbus families already use Base-14 text, with registered
  family-name checks. Other outline fonts still use native glyph paths.
- Add font subsetting and searchable text mappings for native glyph fallback.
- Support bitmap-only fonts in painted or clipped text paths.
- Support raw C_GRAPHIC bytes in saved text fields with the required
  graphic callback/data.

## Graphics and images

- Support non-copy mix modes.
- Support custom hatch and bitmap patterns.
- Support pointer/optr bitmap records and colored FillBitmap.
- Support palette changes between slices of one indexed bitmap.
- Add vector Boolean unions for fills and clips. The current union route
  uses native regions at 300 dpi.
- Derive dashed hairline spacing from the target resolution. The current
  zero-width dash scale is 1/16 point.

## Output size and limits

- Add PDF 1.1-compatible output compression and reusable image XObjects.
- Replace the fixed object-offset table to support more than 256 pages.
- Extend the 31-level saved-state limit, 32760-byte output-record limit
  and 32-byte native glyph-command limit.
- Extend the 16.16 coordinate and three-point arc-fitting range.
