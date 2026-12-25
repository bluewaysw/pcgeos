# 2 Migrating Programs to the Current SDK

The current PC/GEOS SDK requires the Watcom C compiler, whereas the older,
DOS-based SDK required the Borland 4.5 compiler. This results in
several changes that must be made to the code so that the program can be compiled
and run.

## 2.1 File and Directory Names

- The file extensions `.goc` and `.goh` must be in lowercase.
- The names of the following files must be entirely in lowercase:
  - `.gp` files, e.g., `iconed.gp`
  - `.rev` files, e.g., `iconed.rev`
  - the `local.mk` file
- For Windows users: Git is case-sensitive, even on Windows!
  - Never rename a file managed by Git using Windows Explorer if you are changing the case.
    Always use `git mv` instead.
  - As an alternative, you can use a Git-integrated Explorer add-on, such as TortoiseGit, to rename files.

- Notes:
  - The case of code file names does not matter. Lowercase
    or mixed case with a lowercase letter at the beginning should
    be preferred.
  - Main and subfolders should start with a capital letter and otherwise be
    written in lowercase. Only `UI` is written entirely in uppercase:

        Instf/Main
        Instf/Art
        Instf/UI

## 2.2 The .gp File

- Resource names must be capitalized exactly as they appear in the UI file.
- The capitalization of exported classes
  must match that in the header file.
- For libraries, exported routines are written in capital letters.
- Notes:
  - A `platform` statement should be avoided. Use a `platform` statement
    only if you want compatibility with earlier GEOS versions, e.g., with
    Breadbox 4.1.3, which cannot be achieved otherwise.

## 2.3 The local.mk File

- Copyright Notice in `LINKFLAGS`
  - The copyright notice must be enclosed in quotation marks; replace `\20` with normal
    spaces.

        LINKFLAGS += -N "Made for freeGEOS"

- C Compiler Flags `XCCOMFLAGS`
  - All Borland-specific flags must be removed. In particular, the
    flags `-d` and `-dc` lead to strange or misleading compiler errors.
    Also remove all comments that refer to Borland compiler flags.
  - Special compiler flags are normally not required. The default values
    are generally sufficient.

## 2.4 Project .goh File

- Make sure that all structure instance variables are initialized. For example:

      @instance PaletteEntry  MCI_color = { 0, 0, 0 };
      @instance GeodeToken    MCI_token = { "    ", 0 };
      @instance Rectangle     MCI_bitmapBounds = { 0, 0, 0, 0 };

- For libraries that use global variables, the exported routines must be declared as `extern`
  and `_export _pascal` in both the header file (.goh) and the code file (.goc).

      extern char* _export _pascal FileToolFindLastDotChar(char *text);

## 2.5 The .rev File

- It is strongly recommended that you maintain a `.rev` file. If you have none, create one
  using the *grev* tool.
- The `.rev` file specifies the ProtocolNumber and the ReleaseNumber for your geode. See
  documentation in [Concepts Book, Chapter 6.1.8](../Concepts/cappl.md#618-geode-protocols-and-release-levels)
  for details on these structures.
- A short description can be found in the paper [Optimizing your Application](poptimize.md#63-version-management).

## 2.6 GOC Code Files

- Formatting

  The following is strongly recommended:
  - Indent text blocks by 4 spaces.
  - Use a tab width of 8.

- Umlauts and Special Characters

  In VisMonikers (e.g., `GI_visMoniker`), characters with a code greater than 0x80
  (e.g., German umlauts) must be replaced with their hexadecimal representation.
  Use the form `\x8F`, not `\x08F`.
  Octal isn't safe because it can also be misunderstood. It is recommended to
  do this in all text fields (`chunk char`, `GTXI_text`, etc.).

  If a hexadecimal representation is followed by a character that is itself a
  hexadecimal digit, that character must also be written as a hexadecimal code,
  or a wrong character is created. There is no error message if you forget this.
  This applies, for example, to:

  - `Schließen`, because the code for `ß` is followed by an `e`,
  - `Zurück`, because the code for `ü` is followed by a `c`.

- Included header files

  - The capitalization of included header files must match exactly.
  - In paths, forward slashes (`/`) must be used instead of backslashes (`\`)
    to ensure the code is compatible with Linux.

        @include <Objects/gViewCC.goh>

- Floating-point numbers

  - The following data types can still be used for calculations with floating-point numbers:

    - `float`: 4 bytes (IEEE32).
    - `double`: 8 bytes (IEEE64), approximately 12 decimal places,
    - `long double`: Also 8 bytes, because of the Watcom C compiler, therefore not recommended.

  - The definition of `FloatNum` was changed.

    Old version: `typedef long double FloatNum;`

    New version: `typedef FloatNumStruct FloatNum;`

    The reason for this is that the `long double` data type was 10 bytes in Borland, but
    is (currently) only 8 bytes in Watcom. With the new definition, `FloatNum` remains 10 bytes in size.

    This change intentionally causes a compiler error if `long double` and `FloatNum` are still used as equivalents. The corresponding code sequences must be corrected.

  - The following routines, among others, are available for conversion. Their definitions and additional
    routines for working with the floating point stack (FPStack) can be found in the file `CInclude/math.h`.

        FloatIEEE64ToGeos80()   /* double ==> FPStack */
        FloatIEEE32ToGeos80()   /* float ==> FPStack */
        FloatDwordToFloat()     /* signed dword ==> FPStack */
        FloatWordToFloat()      /* signed word ==> FPStack */
        FloatPopNumber()        /* FPStack ==> FloatNum structure */

        FloatPushNumber()       /* FloatNum structure ==> FPStack */
        FloatGeos80ToIEEE64()   /* FPStack ==> double */
        FloatGeos80ToIEEE32()   /* FPStack ==> float */
        FloatToDword()          /* FPStack ==> signed dword or signed word */

- Inline Assembly

   If you're having trouble with inline assembler, try removing the semicolon at the end.

        #define PUSHDS __asm push ds /* push ds */

- For libraries that use global variables, the exported routines must be declared as `extern`
  and `_export _pascal` in both the header file (.goh) and the code file (.goc).

      extern char* _export _pascal FileToolFindLastDotChar(char *text)
      {
        <code here>
      }

## 2.7 Compiling in LOCAL_ROOT

- For programs and libraries whose code is located in your %LOCAL_ROOT%, `pmake` must be run directly in
  the project folder, not under `pcgeos/Installed/...`.

  This automatically increases the value of RN_engineering in the .rev file.

- The LDF files for libraries compiled in your %LOCAL_ROOT% should be placed in the directory
  `LOCAL_ROOT/Include`, not in `ROOT_DIR/Installed/Include`.

  `pmake full` handles this automatically.

## 2.8 Assembler Modules

Assembly sub-modules need a manager-file that is named <downcased_name_of_module_or_dir>Manager.asm.
This file is the module entry and includes all the other files. For example, the MSet example library
has a sub-folder `pcgeos\Library\SDK_C\MSet\AsmCalc`. Then the file "asmcalcManager.asm"
is needed in the AsmCalc folder.

## 2.9 Translation File When Transferring to English

Geodes should be present in the PC/GEOS repository in the English version. If the program to be migrated
is written in another language, such as German, all text in the code should be translated. If a translation file (in this example, from German to English) already exists, it can be used. The procedure
using the *ResEdit* tool is described here. You should save the files after each step.

In the step-by-step procedure described below, Step 5 can be handled quite well by AI. Of course,
there may be alternative ways to use AI. Relying entirely on AI to translate the texts can be risky,
as you should verify whether the translation is still accurate in the given context.
Care should also be taken to ensure that keyboard shortcuts are assigned in a meaningful
and unambiguous way.

1. Open the existing translation file (from German to English) in *ResEdit*. Export the current
   translation so that the English and German texts are saved.
   This is done using the menu item: File ->  `Export ASCII Translation File`

2. Create a new translation file for the geode.
   - Compile with `pmake full`. This automatically calls the *loc* tool, which creates the required `.vm` file.
   - Copy the NC-Geode and the `.vm` file to the source installation specified in *ResEdit*.
   - Use *ResEdit* to create a new translation file for the geode.
   The German texts are now displayed on the left and right sides.

3. Create a backup of both translation files - hoping we won’t need them.

4. Modify all chunks in the new translation file. To do this, for example,
   insert a space or a line break and then
   remove it again. Otherwise, during the update (Step 6), the German text on the right side
   will also be replaced by the English version.

5. Step by step, replace the German text in the code with the English text from Step 1.
    Compile the program repeatedly throughout this process to identify any issues as early as possible .

    In the file exported in Step 1, the placeholders appear in the form `@1`. When
    transferring them to the code, they must be replaced as follows:

         @1 → \01
         @2 → \02

   Currently, text may only contain placeholders such as `\01` and `\02` once each.
   Using `\01` or `\02` twice will cause *ResEdit* to fail to recognize the chunk.

6. Update the translation file after each step.
   - Compile using `pmake full` and copy the NC-Geode and the `.vm` file as in Step 2.
   - In *ResEdit*, update the translation file: File menu -> Update -> `Update Translation File`.
   Due to the
   changes made in Step 4, the English texts should now appear on the left, while the
   German texts remain on the right.

Once you're done, you'll have code that's entirely in English and a translation file that
can be used to translate the code back into the original language.

## 2.10 Curious Error Messages and Their Real Causes

Please note: This list is not exhaustive, and the messages may differ between Linux and Windows.

----

     Error D:/G6/PCGEOS/Appl/IconEd/UI/appui.goc 8842: Illegal SJIS character 0x806e

**Cause:** A non-ASCII character (bit 7 set) was used in a text string (typically a VisMoniker).
Or perhaps an octal representation was chosen.

**Solution:** The character must be inserted into the text as a hexadecimal code. If a character follows that
could itself be a hexadecimal character - for example, an `e` - then that character must also be replaced.

----

      D:\G6\PCGEOS\CInclude\graphics.h(992): Error! E1009:      Expecting , but found 1
      D:\G6\PCGEOS\CInclude\graphics.h(992): Error! E1127:      Type required in parameter list

**Cause:** `XCCOMPFLAGS -dc` was not removed from `local.mk`.

----

**mkmf**

      The instruction at 0x00404473 referenced memory at 0x00000000.
      The memory could not be read.
      Exception fielded by 0x0040df20

   This is followed by a stack dump.

   Or (on Linux)

        E1161: No identifier provided for '-D'

**Cause:** `XCCOMPFLAGS -d` was not removed from `local.mk`.

----

      Assertion Failed: FALSE, function RenameFileSrcMapEntry, file D:\G6\PCGEOS\Tools\glue\main.c, line 271.

Or (on Linux)

       E1087: Missing matching #endif directive.

**Cause:** One of the files does not end with a blank line or a final line break.

----

     Error MUSIC.obj: invalid object module (not VM or MS format)
     Error PROCESS.eobj: invalid object module (not VM or MS format)

**Cause:** The file extensions (.goc, .goh) are not in lowercase.

----

      Assertion Failed: ssd->nodata || ssd->roff == sd->foff + ((int)(sd->size+15) & (int)~15) + (nrel + ssd->nrel) * fileOps->rtrelsize,
      function GeoWrite, file D:\G6\PCGEOS\Tools\glue\geo.c, line 1881.

      ABNORMAL TERMINATION

**Cause:** There is an empty data resource.

**Solution:** Add a dummy chunk to the empty resource or remove the resource.

----

      Error sprite.gp 60:
      Cant find required library geos in any of the platform files

      Error sprite.gp 60:
      Cant find required library ansic in any of the platform files

**Cause:** A library was specified as `exempt` in the .gp file.

**Solution:** In this case, a `platform` statement must be used.

----

      Document/database.goc(326): Error! E1149: Expecting constant but found ppnumber

**Cause:** A closing parenthesis `)` is missing in an EC macro.

[About](pabout.md) <-- &nbsp;&nbsp; [Table of Contents](../papers.md) &nbsp;&nbsp; --> [Common Mistakes of New GEOS Programmers](pmistakes.md)
