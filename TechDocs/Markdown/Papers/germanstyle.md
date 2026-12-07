Kopiere den folgenden Inhalt und speichere ihn als Datei mit der Endung .md:

# Stilhandbuch für PC/GEOS

Dieses Dokument enthält Richtlinien für eine einheitliche und leicht verständliche Benutzeroberfläche in PC/GEOS.

Es wurde in den 1990er-Jahren verfasst und 2026 für das freeGEOS-Projekt übernommen.

Das Original dieser Datei ist unter `/Library/User/Doc` als `StyleGuide.doc` gespeichert.
In diesem Ordner finden sich viele weitere Dateien, die die Konzepte hinter der GEOS-Benutzeroberfläche und den zugehörigen Objekten erläutern.

## 1 Gedanken zum Stilhandbuch für PC/GEOS

Verfasst von *Doug*.

Wir brauchen ein Stilhandbuch.

Ich war nicht immer dieser Meinung – einer der Grundsätze des „Generic UI“-Konzepts ist, dass die Software die Oberfläche einer Anwendung so gestaltet, dass sie dem Stilhandbuch der jeweils verwendeten spezifischen Benutzeroberfläche entspricht. Wir brauchen also kein Stilhandbuch, oder?

Falsch. Es gibt eine Reihe von Problemen, zu deren Lösung ein Stilhandbuch beitragen könnte:

1. Das Generic-UI-Konzept selbst funktioniert nur in dem Maße, in dem die Entwicklerin oder der Entwickler die „generische Oberfläche“ korrekt einrichtet.

2. Auf dem Weg zur einzig wahren Generic UI haben wir einige Abkürzungen genommen. Im Grunde stecken mehr Elemente von Motif und PM in der generischen Oberfläche, als unbedingt nötig wären.

   Größtenteils hindert das neue spezifische Benutzeroberflächen nicht daran, ihren eigenen Weg zu gehen. Es bedeutet lediglich, dass PM und Motif einfacher aufgebaut sein können, weil sie weniger Aufwand betreiben müssen, um ihre eigenen Stilregeln durchzusetzen.

   Deshalb müssen sich Entwicklerinnen und Entwickler an Vorgaben halten wie: „Textbeschriftungen sollten im Allgemeinen kleingeschrieben werden, wobei das erste Zeichen großgeschrieben wird“, und an die Standardreihenfolge der Hauptmenüs.

3. Anwendungen enthalten trotz der unzähligen stilkonformen Objekte, die wir bereitstellen, immer noch eigenen Code. (Oh nein! Wie konnte das passieren? :)

Wenn ich mir Microsofts neuen „Application Design Guide“ ansehe, habe ich den Eindruck, dass sich ein Stilhandbuch für PC/GEOS ziemlich schnell zusammenstellen ließe. Dem Kapitel „Principles of User Interface Design“ widmen sie genau vier Seiten, die aus ein paar Absätzen und einem Literaturverzeichnis bestehen.

Von den übrigen 212 Seiten bestehen meiner Schätzung nach gut zwei Drittel aus Einzelheiten, die in PC/GEOS vor Entwicklerinnen und Entwicklern verborgen sind, etwa die Abstände zwischen Schaltflächen in einer Antwortleiste, das richtige Erscheinungsbild eines Druckdialogs und so weiter.

Ich werde anfangen, relevante Informationen zu sammeln, sobald ich darauf stoße, und sie in `/Library/User/Doc/StyleGuide.doc` ablegen.

## 2 Richtlinien für Beschriftungen

Verfasst von *Matt*.

Beachten Sie beim Erstellen von Textbeschriftungen die folgenden Richtlinien. „Textbeschriftung“ bezeichnet hier jeden Text in Menüs, auf Schaltflächen, in Dialogfeldern und anderen Bildschirmbereichen, der Elemente der Benutzeroberfläche bezeichnet.

### *2.1 Jedes Wort außer bestimmten kurzen Wörtern großschreiben*

Schreiben Sie jedes Wort groß, außer:

- Nebenordnende Konjunktionen wie „und“, „aber“ und „oder“
- Artikel wie „der“, „die“, „das“ und „ein“
- Präpositionen mit höchstens drei Buchstaben wie „an“, „in“ und „von“

**Beispiele:**

- Baudrate
- Zeichen pro Sekunde
- Blinkrate der Einfügemarke
- Lautsprecherlautstärke

### *2.2 Längere Präpositionen großschreiben*

Schreiben Sie Präpositionen mit vier oder mehr Buchstaben groß.

**Beispiele:**

- Dateien Mit Ordnern Entfernen
- Nummer Ab Erster Seite

### *2.3 Das erste und letzte Wort großschreiben*

Schreiben Sie das erste und das letzte Wort unabhängig von ihrer Wortart groß.

**Beispiele:**

- Über OS/90 Write
- Text Positionieren An

### *2.4 Zusammengesetzte Eigenschaftswörter mit Bindestrich großschreiben*

Schreiben Sie das zweite Wort in zusammengesetzten Eigenschaftswörtern mit Bindestrich groß, außer wenn es aus höchstens zwei Buchstaben besteht.

**Beispiele:**

- Diskettenlaufwerk mit hoher Kapazität verwenden
- Vom eingebauten Diskettenlaufwerk kopieren

> **Hinweis:** Ein zusammengesetztes Eigenschaftswort ist eine nähere Bestimmung, etwa ein Adjektiv, die aus mehr als einem Wort besteht. Beispielsweise gilt das englische Adjektiv „large-capacity“ in der Wortgruppe „large-capacity disk drive“ als zusammengesetztes Eigenschaftswort, weil es aus mehr als einem Wort besteht und das Substantiv „disk drive“ näher bestimmt.
>
> Das Eigenschaftswort „large“ in der Wortgruppe „large disk drive“ ist dagegen einfach, weil es nur aus einem Wort besteht.

## 3 Richtlinien für Meldungen

Verfasst von *Matt*.

Alle Meldungen, die Benutzerinnen und Benutzer sehen, sollten klar, knapp, unmittelbar verständlich und mit allen anderen Meldungen im System einheitlich sein.

### *3.1 Direkt und sachlich schreiben*

Sprechen Sie die Benutzerin oder den Benutzer auf Augenhöhe an.

### *3.2 Überwiegend im Aktiv schreiben*

Die meisten Sätze beschreiben eine Handlung, und das Aktiv eignet sich dafür am besten.

**Verwenden:**

> Legen Sie bitte die Systemdiskette in Laufwerk A ein.

**Nicht:**

> Die Systemdiskette sollte in Laufwerk A eingelegt werden. *(Passiv)*

***Technischer Hinweis***
>
> Das Aktiv können Sie sich als eine Möglichkeit vorstellen, Sätze mit aussagekräftigen Tätigkeitsverben statt mit schwachen Formen des Verbs „sein“ zu formulieren.
>
> Grammatisch hängt es davon ab, ob das Subjekt des Satzes die Handlung ausführt oder von ihr betroffen ist, ob der Satz im Aktiv oder Passiv steht.
>
> In einem Aktivsatz führt das grammatische Subjekt eine Handlung aus. Zum Beispiel:
>
>> Ted warf den Ball.
>
> Ted, das grammatische Subjekt des Satzes, führt die Handlung aus – nämlich den Ball zu werfen.
>
> In einem Passivsatz hingegen führt das grammatische Subjekt keine Handlung aus, sondern ist von ihr betroffen. Zum Beispiel:
>
>> Der Ball wurde von Ted geworfen.
>
> Der Ball, das grammatische Subjekt des Satzes, ist von einer Handlung betroffen – er wird geworfen.
>
> In beiden Beispielsätzen führt dieselbe Person die Handlung aus: Ted wirft den Ball. Nur im Aktivsatz ist Ted jedoch das grammatische Subjekt.
>
> Manchmal ist die handelnde Person nur mitgemeint, wie in diesen Beispielen:
>
>> Legen Sie bitte die Systemdiskette ein.
>
>> Die Systemdiskette sollte eingelegt werden.
>
> In beiden Sätzen ist „Sie“ als handelnde Person gemeint:
>
>> Legen Sie bitte die Systemdiskette ein.
>
>> Die Systemdiskette sollte [von Ihnen] eingelegt werden.
>
> Es gelten weiterhin dieselben Regeln.
>
>> **Faustregel:** Wenn das Hauptverb eines englischen Satzes eine Form von „to be“ enthält und der Satz keine Gleichsetzung ausdrückt – also nicht die Form „x ist y“ hat –, steht er wahrscheinlich im Passiv.

### *3.3 Eine Frage stellen, wenn eine Entscheidung getroffen werden soll*

**Verwenden:**

> Möchten Sie die Datei „Mein Dokument“ vor dem Beenden speichern?

**Nicht:**

> Die Datei wird vor dem Beenden gespeichert.

- ***Keine überflüssigen Aufforderungen hinzufügen***

  Ergänzen Sie eine Frage nicht um überflüssige Anweisungen.

  **Nicht:**

  > Möchten Sie die Datei „Mein Dokument“ vor dem Beenden speichern? Klicken Sie auf „Ja“, um die Datei zu speichern.
  > Klicken Sie auf „Nein“, um das Programm ohne Speichern zu beenden.

- ***Niemals Aufforderungen anstelle einer Frage verwenden***

  **Nicht:**

  > Klicken Sie auf „Ja“, um die Datei „Mein Dokument“ vor dem Beenden zu speichern. Klicken Sie auf „Nein“, um das Programm zu beenden, ohne die Datei zu speichern.

- ***Die zweite Person im Indikativ verwenden***

  Formulieren Sie Fragen in der zweiten Person und im Indikativ, indem Sie die Benutzerin oder den Benutzer direkt ansprechen.

  **Beispiele:**

  > Möchten Sie die Datei „Mein Dokument“ löschen?

  > Möchten Sie mehr Speicher zum Drucken dieses Dokuments zuweisen?

  > Die Diskette „Ihre Dateien“ enthält Dokumente. Möchten Sie diese löschen?

  **Nicht:**

  > Soll ich die Datei „Mein Dokument“ löschen?

  > Die Diskette wird formatiert.

- ***Fragen mit Ja-/Nein-Antworten bevorzugen***

  Verwenden Sie nach Möglichkeit Fragen, auf die mit „Ja“ oder „Nein“ geantwortet werden kann.

  Wenn sowohl „Ja“ als auch „Nein“ eine weiterführende Aktion auslösen – also beide etwas bewirken –, sollten Sie zusätzlich die Option „Abbrechen“ anbieten.

  Wenn „Nein“ dagegen keine weiterführende Aktion auslöst, also gleichbedeutend mit „Abbrechen“ ist, ist die Option „Abbrechen“ nicht erforderlich.

- ***Fragen kurz halten***

  Gehen Sie davon aus, dass Benutzerinnen und Benutzer ohne zusätzliche Erklärung herausfinden können, wie sie auf eine Frage antworten. Überlassen Sie ausführliche Erläuterungen dem Handbuch.

  Stellen Sie unkomplizierte, knappe Fragen, bieten Sie einfache Antwortmöglichkeiten und einen sicheren Ausweg für den Fall, dass jemand nicht weiß, wie er antworten soll – beispielsweise ein „Nein“, das keine Daten verändert, oder die Option „Abbrechen“.

### *3.4 Für Handlungsanweisungen den Imperativ verwenden*

Verwenden Sie den Imperativ, wenn die Benutzerin oder der Benutzer eine Handlung ausführen soll. Der Imperativ hat die Form einer Aufforderung oder Anweisung.

**Beispiele:**

> Legen Sie bitte die Diskette „Steves Dateien“ in Laufwerk A ein.

> Sie können Ihren Computer jetzt ausschalten.

### *3.5 Das Verb „sein“ vermeiden*

Vermeiden Sie das Verb „sein“ in allen seinen Formen. Als eines der häufigsten Verben ist es zugleich eines der schwächsten. Verwenden Sie stattdessen aussagekräftige Tätigkeitsverben.

**Verwenden:**

> Beim Lesen der Diskette trat ein Fehler auf.

**Nicht:**

> Beim Lesen der Diskette war ein Fehler aufgetreten.

### *3.6 Vertrauliche oder hochtrabende Sprache vermeiden*

Schreiben Sie weder vertraulich noch hochtrabend. Vermeiden Sie übertriebene Ausrufe wie „Voilà!“ und Fachjargon, mit dem Benutzerinnen und Benutzer möglicherweise nicht vertraut sind.

### *3.7 Kurze Sätze und Wörter verwenden*

Verwenden Sie kurze Sätze und kurze Wörter. Sie erleichtern das schnelle Verständnis.

### *3.8 Subjekt und Verb beieinander halten*

Stellen Sie das Subjekt des Satzes nahe an das Verb und platzieren Sie beide möglichst weit vorn im Satz. Vermeiden Sie lange Subjekte.

### *3.9 Einleitende Floskeln vermeiden*

Vermeiden Sie einleitende Floskeln, die den eigentlichen Satzinhalt verzögern. Vermeiden Sie insbesondere Formulierungen wie:

- Es ist ...
- Es gibt ...
- Es ist notwendig ...
- Es ist wichtig ...

### *3.10 Groß- und Kleinschreibung wie in normalen Sätzen verwenden*

**Verwenden:**

> Beim Lesen der Diskette ist ein Fehler aufgetreten.

**Nicht:**

> Beim Lesen Der Diskette Ist Ein Fehler Aufgetreten.

### *3.11 Vollständige Sätze mit einem Punkt abschließen*

Setzen Sie an das Ende von Aussagen, die vollständige Sätze bilden, einen Punkt.

### *3.12 Satzfragmente nicht mit einem Punkt abschließen*

Setzen Sie an das Ende von Satzfragmenten keinen Punkt.

### *3.13 Satzfragmente und vollständige Sätze nicht mischen*

Mischen Sie in derselben Meldung keine Satzfragmente und vollständigen Sätze.
Eine Ausnahme gilt, wenn ein Satzfragment als Überschrift dient.

### *3.14 Nach Satzzeichen ein Leerzeichen verwenden*

Setzen Sie nach üblichen Satzzeichen nur ein Leerzeichen.

### *3.15 Technische Begriffe nicht als Verben verwenden*

Vermeiden Sie es, technische Adjektive und Substantive als Verben zu verwenden – beispielsweise das englische „interface“.

### *3.16 Bestimmte Abkürzungen vermeiden*

- `etc.` – verwenden Sie stattdessen **und so weiter**.
- `e.g.` – verwenden Sie stattdessen **zum Beispiel**.
- `i.e.` – verwenden Sie stattdessen **das heißt**.

## 4 Richtlinien für Dialogfelder

Verfasst von *Andrew*.

### *4.1 Standarddialogfelder verwenden*

Verwenden Sie nach Möglichkeit eine der `StandardDialogBoxType`-Optionen und `UserStandardDialog()`.
Damit stehen standardisierte Dialogfelder und Meldungen für viele häufige Fehler bei Dateioperationen zur Verfügung.

### *4.2 Eigene Dialogfelder vermeiden*

Wenn Sie keine der `StandardDialogBoxType`-Optionen verwenden können, verwenden Sie trotzdem `UserStandardDialog()`, übergeben Sie aber Ihre eigenen Fehlermeldungstexte.

Erstellen Sie **kein** eigenes Dialogfeld in Ihrer `.ui`-Ressource. Verwenden Sie das Standarddialogfeld.

### *4.3 Aussagekräftige Fehlermeldungen schreiben*

Wenn Sie einen eigenen Fehlermeldungstext erstellen, formulieren Sie ihn einfach, aber auch ausführlich. Geben Sie den Benutzerinnen und Benutzern möglichst viele Informationen.

Wenn die Diskette voll ist, zeigen Sie kein Dialogfeld mit folgender Meldung an:

> Fehler beim Erstellen der Datei

Zeigen Sie stattdessen eine Meldung wie diese an:

> Auf der Diskette ist nicht genügend Platz, um das Dokument Foo zu erstellen. Löschen Sie Dateien mit GeoManager.

Versuchen Sie immer, einen Hinweis darauf zu geben, wie das Problem gelöst werden kann. Zum Beispiel:

> Die Wörterbuchdatei für die Rechtschreibprüfung fehlt. Versuchen Sie, PC/GEOS erneut zu installieren.

Gute Fehlermeldungen zu formulieren, kann mühsam sein, gehört aber zu den wichtigsten Aspekten einer wirklich benutzerfreundlichen Umgebung.

Beispiele für gute Fehlermeldungstexte finden Sie in den `SDS_*`-Zeichenfolgen unter:

`pcgeos/Library/SpecUI/CommonUI/CMain/cmainUIDocumentControl.ui`

