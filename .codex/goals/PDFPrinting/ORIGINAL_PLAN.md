# Original task

Implement the PDF review proposals on native-pdf-printer-1160:

- Correct ordinary text character width and weight.
- Support partial drawing masks and standard hatch fills.
- Support TS_OUTLINE.
- Add native glyph fallback for unsupported ordinary characters and fonts.
- Keep non-copy mix modes, colored FillBitmap, pointer/optr records, changing
  sliced palettes, DBCS, bitmap-only text paths, current numeric limits,
  exact vector Boolean unions and exact dashed hairlines as explicit limits.
- Check standard inline graphic recording before adding callback support.
- Use /home/konstantinmeyer/pcgeos-tools/prompt/goal_continuity.md for handoffs.

Keep GEOS stopped. Build changed geodes through aihelp.py, check every
 diagnostic, preserve line endings, and update swat.rc for compiled geodes.
Do not commit or push.

## User request

Okay, implement these as proposed, respecting the aforementioned tradeoffs ("The following can remain explicit limits for an initial SBCS PR"). Use goal_continuity.md as a prompt for handoffs in case tokens run out.
