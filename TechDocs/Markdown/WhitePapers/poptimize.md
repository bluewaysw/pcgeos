# 6 Optimizing your Application

This document contains some tips how to optimize your application. It was written in the
1990s and adopted for the freeGEOS project in 2026.

## 6.1 Speed and Heap Usage

The following are some points to consider for optimizing your Geos application.

- Don't keep blocks locked longer than necessary, as this fragments the memory and
  causes the memory manager grief.

  If you are in a loop or something that frequently accesses a block, keep the block
  locked, as frequent locking and unlocking takes up unnecessary CPU cycles.

  Make sure to always use movable blocks. `HF_FIXED` blocks are always bad because
  they fragment the fixed heap space.

- Static variables are stored in `dgroup`. `dgroup` doesn't move, so pointers to
  data in `dgroup` can be maintained without needing to lock or dereference them.

  The trade-off is that a large `dgroup` is more likely to cause memory fragmentation
  and thus give grief to the memory manager.

- When possible, use `ChunkArrays` rather than `HugeArrays`. While huge arrays allow
  arrays to be larger than 64K, they do so through a level of abstraction that requires
  more computing to access an item in the array. The same is true of DB items.

- When performing visual updates, use `VUM_DELAYED_VIA_APP_QUEUE`. This will allow all
  the updates to occur simultaneously, thus preventing redundant UI calculations.

- Processing a message call takes a minimum of three times as long as a routine call,
  so use routines in loops or other parts of code that require speed efficiency.

- Code that must run quickly can be run by a separate thread with the `ThreadPriority`
  set appropriately—something higher than `PRIORITY_FOCUS`.

  See the special information about `ThreadCreate()` in the documentation.

- When using graphics, gstrings are generally faster than bitmaps for images that are
  comprised mostly of geometric shapes.

  For drawing bitmaps, `GrFillBitmap()` is faster than `GrDrawBitmap()`,
  but the bitmap is drawn in monochrome.

- For performance reasons, avoid calculations with `float` and `double`. Use integer
  arithmetic, `WWFixed`, or the `Float~` routines instead.

- Prefer MemAlloc() over malloc(). Use malloc() only for small memory allocations that will be released after a short time.

## 6.2 Readability and Maintainability

- Formatting
  - Indent text blocks by 4 spaces.
  - Use a tab width of 8.
  - Put the opening and closing braces of a function definition on separate lines.
  - Inside functions, keep the opening brace of a block on the same line as the statement that introduces it.

  Example

      void DemoFunc(int value)
      {                                 /* separate line for opening brace */ 
          if ( value >= 0 ) {           /* same line as the if-statement for opening brace */ 
              MessageBox("positive or zero"); /* zero is not positive */
          } else {
              MessageBox("negative");
          }
      }

- Use CamelCase for function names.
- Use descriptive names for variables and functions wherever possible.
- Start variable names with a lowercase letter, but start function names with an uppercase letter.
- Use UPCASE_LETTERS for constants, just as is done for message or hint identifiers.
- Use consitent naming conventions in your project. For exmaple:
  - Some people names handles with a trailing `H` and pointers with a trailing `P`.
  - Other people names handles with a trailing `Han` and pointers with a trailing `Ptr`.
  - All functions that deal with the same topic might start with the same prefix, such as ToolCheckFile(), ToolCreateName(), or UndoOpenUndoFile(), UndoCloseUndoFile(), UndoUpdateTriggerMonikers(), etc.
- Follow the C89 standard.
- Use only /* ... */ for comments.
- Use comments to explain the ideas behind your code. Don't assume that the code is "self-explanatory."
  Don't forget to explain what the parameters mean.

  Note: The structure of the comment block above the function is just one possible example.

      /*--------------------- DrawFullPalette ---------------------
       *  Purpose:   Draw 256 color palette for icon editors special color selectors
       *  Strategy:
       *  Parameters: gstate: Handle of the gstate to draw to
       *  Return:    -
       ---------------------------------------------------------------------------*/
      void DrawFullPalette(GStateHandle gstate) {
      PaletteEntry  *palette;
          /*
           * Find a valid palette pointer, then draw palette. 
           * IconLockGlobalPalette() locks the bitmaps custom palette, if
           * we have one, or the GEOSStandardPalette, if not.
           */
          palette = IconLockGlobalPalette();
          ITDrawFullPalette(gstate, palette, 256, global.currentPaletteIndex,
                            MORE_COLORS_TOP_BLOCK_SIZE, MORE_COLORS_BOTTOM_BLOCK_SIZE, MORE_COLORS_MARGIN );
          IconUnlockGlobalPalette();
      }

- Take a look at the code in the PC/GEOS repository to get a feeling for
  the style in which PC/GEOS programs are written and how the code is commented.

## 6.3 Version Management

- Use git. Git is used for the official PC/GEOS repository. You should also use git
  for your LOCAL_ROOT repository.

- It is strongly recommended that you maintain a `.rev` file.
  - This file specifies both the ReleaseNumber and the ProtocolNumber of the geode.
    A description of this structures can be found in the
    [Concepts Book, Chapter 6.1.8](../Concepts/cappl.md#618-geode-protocols-and-release-levels).
  - A `.rev` file is mandatory for a library to avoid compatibility issues. In this context the
    ProtocolNumber is very important. See documentation in [Concepts Book, Chapter 6.1.8](../Concepts/cappl.md#618-geode-protocols-and-release-levels) for details.
  - The ReleaseNumber is not used by the system for comatibility checking. But the Uni-Installer
    uses the ReleaseNumber to determine whether a file should be
    replaced by a newer version or not.
  - Increase the ReleaseNumber when you fix a bug or add a new feature. Use the *grev* tool for this purpose.
    In short, if you
    - fix a bug: increase RN_change
    - add a new feature: increase RN_minor
    - do major changes like a new look and feel or major feature updates: increase RN_major
  - For Geodes located in the your private PC/GEOS repository (%LOCAL_ROOT%/pcgeos), `pmake` automatically
    increases the low significat ReleaseNumber value (RN_engineering).
  - For Geodes located in the official PC/GEOS repository (%ROOT_DIR%/pcgeos), `pmake` does not touch the
    release number automatically. Furthermore the RN_engineering value is replaced by the build number
    when the target is build for official release.
    The corresponding value in the `.rev` file is not used.

- Use the Install Creator Tool to distribute programs. The corresponding Universal Installer handles the
  installation process intelligently. It will not replace any library or program with a older
  version - unless you explicitly specify this.
  
[Writing Solid Code in GEOS](psolidcode.md) <-- &nbsp;&nbsp; [Table of Contents](../papers.md) &nbsp;&nbsp; --> [Creating Applications with Multiple Source Files](pmultiplesource.md)
