# PDF printing plan

## A. Native text rendering

Use the existing glyph outline decoder for ordinary GEOS outline fonts.
Keep standard PDF fonts for known outline font equivalents. Use native tiles
for ordinary bitmap fonts and outline text; keep bitmap-only retained text
paths unsupported. Preserve
native run advances and decorations. Support outline text. Verify with
focused host checks and EC/NC compilation. Files: pdfGeos.c, pdfStream.asm.

## B. Masks and standard hatches

After A, add bounded rendering for partial line, area and text masks and
standard system hatch fills. Reuse native GEOS drawing where practical.
Preserve physical mask phase, clipping, transparency, and PDF 1.1.
Verify output and bounded memory with focused host checks and EC/NC builds.

## C. Integration and documentation

After A and B, extend PDFPrint examples, update supported features and
remaining limits, verify inline-graphic recording, run the printer ABI
check, and build all changed geodes. Ensure swat.rc has send entries and
ends in c. Live application/viewer checks remain user-run, as required by
AGENTS.md. Report that verification limit clearly.

## D. Native coverage failure

Replace RGB bitmap mask editing after the user reported ILLEGAL_HANDLE in
VMDirty/HugeArrayDirty from the Clr24MaskInfo route during text-field drawing.
Use normal RGB and normal mono tiles, retaining 6400 pixel bytes in total.
Stream coverage and RGB rows separately without holding both array locks.
Verify format selection, transparency, phase and cleanup, including failure
when creating the second bitmap. Build the PDF backend EC/NC. Native rerun
remains user-run; do not claim the driver failure is reproduced host-side.

## E. Capture the unresolved HugeArray failure

The split-bitmap change did not resolve the native crash. Capture the rejected
handle, the HugeArray block/header, video cache fields and PDF pass/tile at the
failure. Use the geos::ILLEGAL_HANDLE callback in swat.rc so the user does not
need manual debugger commands. Filter unrelated failures and restore the
selected frame. Verify the report helper host-side. Keep GEOS stopped here.
Use the resulting native report to make the smallest confirmed correction.

## F. Reject empty native glyph spans

The native report identifies a zeroed, still-locked HugeArray block in the
RGB text pass. TrueType can produce an empty inclusive span after endpoint
rounding. The RGB fill loop turns its zero count into 65536 pixel writes.
Reject empty spans in the font producer and in DrawLRClippedRect, including
cached glyph regions. Verify the actual producer host-side and build
TrueType and VidMem EC/NC. Transfer both drivers for the user's native rerun.
Native confirmation is still required before PR acceptance.

## G. Diagnose the unresolved print hang

The user reports an internal hang before job completion. The incomplete
PDF does not establish shutdown as the cause. Add bounded EC-only raster
progress and page/job completion notices. On Swat attach, capture active
PDF spooler stacks and relevant locals automatically. Verify the reporting
helpers host-side and rebuild PDF EC/NC. Use the next native trace before
changing rendering or stream behavior.

## H. Resolve substituted fonts before choosing raster output

The latest Employee Evaluation job completed successfully. The template's
Nimbus font IDs differ from the installed TrueType replacements. Resolve
the font through FontDrLockFont before FontInfo lookup and copy effective
text attributes after resolution. Keep ordinary outline text on the vector
route. Skip RGB replay for empty coverage and omit fully hidden image
fragments, retaining white foregrounds and partial-row validation. Verify
with focused host checks and EC/NC builds. Confirm size, time and appearance
with the user's next native print.

## I. Pair native font locks correctly

The font-substitution repair introduced a semaphore leak in both font
helpers: FontDrLockFont requires FontDrUnlockFont, not MemUnlock. Correct
the two calls, build PDF EC/NC and require a fresh native run after GEOS
restart. Keep the font substitution and small raster improvements.

## J. Preserve glyph placement through native pen translation

The vector output completes but glyphs overlap at object origins. Set the
temporary glyph pen to document zero after caller matrix changes, before
the font driver queries its position. Consume the setup move separately
from font contours. Check the actual decoder host-side with GEOS pen
semantics, build EC/NC and confirm native appearance.

## L. Correct the reviewed TrueType transform issues

Skip normal width/weight percentage arithmetic and separate script height
from fake-bold horizontal scaling. Preserve X scale, shear and placement.
Check the actual matrix source with Watcom host tests and build TrueType
EC/NC. Native EPS and broad style acceptance remain user-run.
