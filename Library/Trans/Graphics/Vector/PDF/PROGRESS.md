# PR #1322 review fixes

## Goal

Fix the missing PDF-to-zlib product build dependency and add a local stack
guard around deflate. Keep GEOS stopped. Preserve the public ABI, compression
settings, spool thread stack size, and source line endings.

## Plan

- Done: add zlib to the product dependency rule and add PDFDEFLATE.
- Done: build PDF and PDF printer EC/NC; dependencies regenerated.
- Done: check serial/parallel build order and audit the generated code.
- Done: update the knowledge base and swat.rc, then check the final diff.

## Progress

The checkout is at PR head 38a0bfe. The working tree was clean at start.
The PDF Test scripts named in README.md are absent.
The three planned source changes are present. PDF dependencies now include
Internal/threadIn.def. The adapter loads the far pointer and flush value
before it borrows, then restores the caller frame before its epilogue.
DEFLATE is declared in an assembly library segment, as PrintCom does for
ps2pdf. Its call relocation now names the zlib library without a warning.

## Decisions

- The user approved a one-line manual edit of the hand-maintained
  Installed/Makefile. Component Makefiles and dependencies remain generated.
- Use a private Pascal adapter in pdfStream.asm with a 1024-byte stack
  request. Read arguments before borrowing and restore the stack before
  accessing the original frame. Only locked heap data may reach deflate.
- Host builds keep the direct deflate call. No public exports are added.

## Validation

pmake depend completes without diagnostics. aihelp.py built PDF EC/NC, then
pmake lib published pdf.ldf. The printer driver EC/NC build reported BUILD OK.

Clean isolated builds of the zlib/PDF/printer product subgraph passed with
one job and with four jobs. Only the kernel, AnsiC and spool LDFs and the
geos20.plt platform file were seeded. zlib.ldf and pdf.ldf were absent at
start. In both runs, zlib published its LDF before PDF linked, and all six
EC/NC geodes were produced. The fixture must include geos20.plt; without it,
zlib cannot link and no build-order conclusion is possible.

Fresh EC/NC adapter bytes match. Argument offsets are streamP at BP+8 and
flush at BP+6. The wrapper loads both before borrowing, uses far calls with
the correct library relocations, and returns with RETF 6. DEFLATE consumes
its six argument bytes. The token is then popped and returned before the
saved caller registers are restored. Kernel source inspection confirms that
the zero-token and saved-stack paths both preserve AX. No caller-frame
pointer reaches zlib: PdfDocument is locked by the public entry points,
and PdfFlate remains locked from allocation through release.

A control-flow stack audit of the installed Watcom zlib objects found a
maximum of 268 compiler-generated stack bytes for EC and 186 for NC on
the level-one deflate path. This includes local frames, register saves,
arguments and return addresses, but excludes external kernel routines.
The deepest chain is DEFLATE, deflate_fast, _tr_flush_block, build_bl_tree,
build_tree, gen_codes, bi_reverse. Kernel resource-call frames, EC bounds
checks, and lock paths were reviewed separately against the remaining
1024-byte budget. Lock swap-in/reload paths have their own stack guards.
The kernel adds its 100-byte interrupt reserve to the requested amount.

Existing diagnostics remain outside this patch:
- PDF Glue warnings: pdfGeos_TEXT (EC/NC), pdfShape_TEXT (EC), and fixed
  data (EC/NC). Glue warns above 10000 code bytes or 1024 fixed bytes.
- Clean zlib compiles: W120 lvalue casts in DEFLATE.c:254,600 and
  INFLATE.c:89,120; W113 and N2003/N2004 for the two internal state pointer
  types in DEFLATE.c:626; W303 for unused z in INFTREES.c:399. These are
  existing zlib implementation issues, unrelated to PDF's call adapter.
- Clean zlib links: size warnings for DEFLATE_TEXT, TREES_TEXT,
  INFLATE_TEXT, and fixed data.
- Clean printer assembly: unused PrintClearStyles in shared PrintCom
  printcomNoStyles.asm:44. The standard no-style stub is unchanged.

No new diagnostics remain. No GEOS process is running. The suspected runtime
overflow has not been measured or reproduced. The absent README Test scripts
were not run. Line-ending checks and git diff --ignore-space-at-eol passed.
git diff --check passes with core.whitespace=cr-at-eol; the ordinary check
treats the preserved CRLF in Installed/Makefile as trailing whitespace.

## Open issues

No implementation blockers. Existing diagnostics are listed above. Runtime
stack measurement remains outside the approved static-validation scope.

## Current state

Completed. Four tracked files changed; public exports and resource
declarations are unchanged. Installed/Makefile retains CRLF; PDF sources
retain LF. Knowledge entries cover stack borrowing and pmake flag variants.
swat.rc has send entries for zlib, pdf and pdfprn and ends with c.
All task scratch trees have been removed. This file remains uncommitted.

## Next steps

Review or commit the four tracked changes when requested. Do not commit this
progress file unless explicitly requested. Keep GEOS stopped.
