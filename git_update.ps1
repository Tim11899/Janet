Set-Location -Path "C:\Users\tim11\Desktop\Janet"


# Pruefen, ob ueberhaupt Aenderungen vorliegen
$status = git status --porcelain
if ([string]::IsNullOrWhiteSpace($status)) {
    Add-Type -AssemblyName Microsoft.VisualBasic
    [Microsoft.VisualBasic.Interaction]::MsgBox("Keine Aenderungen zum Hochladen gefunden.", "Information", "Git Update") | Out-Null
    exit 0
}

# Eingabefenster fuer den Commit-Grund oeffnen
Add-Type -AssemblyName Microsoft.VisualBasic
$reason = [Microsoft.VisualBasic.Interaction]::InputBox(
    "Was hast du geaendert? (Commit-Nachricht)",
    "GitHub Update - Janet",
    ""
)

# Abbrechen, wenn leer oder auf Abbrechen geklickt
if ([string]::IsNullOrWhiteSpace($reason)) {
    [Microsoft.VisualBasic.Interaction]::MsgBox("Abgebrochen - es wurde nichts committet oder gepusht.", "Information", "Git Update") | Out-Null
    exit 0
}

# Add, Commit, Pull und Push ausfuehren
git add .
git commit -m $reason
if ($LASTEXITCODE -ne 0) {
    [Microsoft.VisualBasic.Interaction]::MsgBox("Fehler bei git commit. Details stehen im Terminal.", "Critical", "Git Update") | Out-Null
    exit 1
}

git pull --rebase
if ($LASTEXITCODE -ne 0) {
    [Microsoft.VisualBasic.Interaction]::MsgBox("Konflikt beim Abholen von GitHub (git pull). Details stehen im Terminal.", "Exclamation", "Git Update") | Out-Null
    exit 1
}

git push
if ($LASTEXITCODE -ne 0) {
    [Microsoft.VisualBasic.Interaction]::MsgBox("Commit lokal erstellt, aber git push ist fehlgeschlagen. Details stehen im Terminal.", "Exclamation", "Git Update") | Out-Null
    exit 1
}

[Microsoft.VisualBasic.Interaction]::MsgBox("Erfolgreich auf GitHub hochgeladen:`n`"$reason`"", "Information", "Git Update") | Out-Null