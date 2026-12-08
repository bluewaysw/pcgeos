# 8 Localize GEOS Programs

## 1. Dateien für die Übersetzung

| Datei | Zweck und Inhalt |
|---|---|
| `.vm`-Datei | Enthält Informationen dazu, was übersetzt werden soll, sowie die Namen der zu übersetzenden Chunks. Sie wird vom Compiler angelegt. |
| `.geo`-Datei | Die zu übersetzende Geode. Sie wird vom Compiler angelegt. Es muss die NC-Version sein, also eine Version ohne „EC“ im Namen. |
| Übersetzer-Datei | Wird von ResEdit angelegt und ist das „Dokument“ von ResEdit. |

Wenn eine neue Version der Geode vorliegt – also eine neue `.geo`- und `.vm`-Datei –, kann die Übersetzer-Datei aktualisiert werden. Anschließend müssen nur die neuen oder geänderten Chunks neu übersetzt werden.

**Wichtig:** Die `.vm`-Datei muss immer zur `.geo`-Datei passen. Gibt es eine neue Version der `.geo`-Datei, wird auch die dazu passende neue `.vm`-Datei benötigt.

### Für Programmierer

Die `.vm`-Datei wird mit `pmakefull` automatisch erzeugt.

Alternativ kann folgender Befehl verwendet werden:

`pmake -n`

Danach folgt:

`loc -o <geodename.vm>`

### Begriffe

- **EC** bedeutet „Error Checking“.
- **NC** steht für „Non Checking“.
- Die NC-Version ist die normale Version.

## 2. GEOS-Installationen und Verzeichnisse

Beispielhafte Verzeichnisstruktur:

| Pfad | Zweck |
|---|---|
| `D:\GEOS` | ResEdit und die eigentliche Übersetzungsarbeit; Arbeitsverzeichnis |
| `D:\Trans\Source` | Zu übersetzende Dateien |
| `D:\Trans\Target` | Übersetzte Dateien |

### Source-Verzeichnis

Im Source-Verzeichnis liegen die zu übersetzenden Dateien:

- `.vm`-Datei: Informationen dazu, was übersetzt werden soll
- `.geo`-Datei: die zu übersetzende Geode in der NC-Version

Die `.geo`-Datei befindet sich in dem Ordner, in den sie gehört, zum Beispiel:

`D:\GEOS\World\Kindermaler`

Die `.vm`-Datei muss im gleichen Ordner liegen.

### Target-Verzeichnis

Im Target-Verzeichnis liegen die übersetzten Dateien. Dort kann die übersetzte Geode getestet werden, zum Beispiel auf Tastaturkürzel.

ResEdit legt die übersetzte Geode in dem Ordner ab, der auch im Original verwendet wurde.

Beispiel:

`D:\GEOS\World\Children Painter\ChildenPainter`

### Speicherort der Übersetzer-Datei

- Eigene Programme: `D:\GEOS\Document\irgendwas`
- Dateien aus dem Repository: `~\Tools\build\product\bbxensem\Trans\German`
- Sonstige Dateien: an einem beliebigen Ort

## 3. ResEdit einrichten

### Source- und Target-Verzeichnis festlegen

- Das Source-Verzeichnis muss so ausgewählt werden, wie es angezeigt wird. Dazu gegebenenfalls in das entsprechende Verzeichnis wechseln.
- Das Source-Verzeichnis kann die eigene GEOS-Installation (Arbeitsinstallation) sein. Das wird jedoch nicht empfohlen.
- Das Target-Verzeichnis muss sich vom Source-Verzeichnis unterscheiden.

Für Programmierer gilt: Source und Target müssen NC-Versionen sein.

### Einmalige Einrichtung

Source- und Target-Installation müssen angelegt werden. Eine einfache Möglichkeit ist, das eigene GEOS zu kopieren.

## 4. Eine neue Übersetzung anlegen

1. Die übersetzbaren Chunks werden angezeigt.
2. Die Übersetzer-Datei unter einem eigenen Namen speichern.

## 5. Eine Datei übersetzen

1. Eine Resource auswählen.
2. Die Texte übersetzen. Die Änderungen werden automatisch gespeichert.
3. Tastaturkürzel festlegen.
4. Falls vorhanden, die Anweisungen beachten.
5. Namen und Benutzernotizen übersetzen.
6. Copyright-Text beziehungsweise den ScreenSaver-Namen übersetzen.

Die neue, übersetzte Geode wird im Target-Verzeichnis angelegt. Anschließend die Übersetzer-Datei speichern.

### Übersetzung testen

Die übersetzte Geode testen, insbesondere auf:

- Tastaturkürzel
- Aussehen der Dialoge, zum Beispiel Textlängen

## 6. Eine neue Version übersetzen

1. Die `.geo`-Datei in der NC-Version und die `.vm`-Datei aktualisieren. Beide Dateien müssen zur gleichen Version gehören.
2. Die Übersetzer-Datei öffnen und aktualisieren.
3. Die aktualisierte Übersetzer-Datei speichern und schließen.
4. Die Übersetzer-Datei erneut öffnen.
5. Nur die Chunks anzeigen lassen, die neu übersetzt werden müssen.
6. Alle Resources durchgehen.
7. Neue oder geänderte Texte übersetzen.
8. Namen und Benutzernotizen übersetzen.
9. Copyright-Text beziehungsweise den ScreenSaver-Namen übersetzen.
10. Die übersetzte Geode anlegen.
11. Die Übersetzer-Datei speichern.
12. Die übersetzte Geode testen.

**Hinweis:** Die Benutzernotizen gehen beim Update verloren.

## 7. Sonderfälle

- Die Original-Geode wurde verschoben.
- Die Original-Geode wurde umbenannt.

[Creating Applications with Multiple Source Files](pmultiplesource.md) <-- &nbsp;&nbsp; [Table of Contents](../papers.md)
