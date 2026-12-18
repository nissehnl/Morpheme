# Generates labelled speech for the slicing test: Windows TTS renders each sentence to a WAV
# and reports every phoneme with its audio position. Output: Tests/data/tts_<n>.wav + .phn (csv: start_ms,dur_ms,SAPI phone id)
param([string]$OutDir = (Join-Path $PSScriptRoot "data"))
Add-Type -AssemblyName System.Speech
New-Item -ItemType Directory -Force $OutDir | Out-Null

$sentences = @(
    "Banana, potato, tomato and a little bit of paprika.",
    "She sells sea shells by the sea shore every summer morning.",
    "The quick brown fox jumps over the lazy dog, then takes a breath.",
    "Hello my friend, how are you doing today?",
    "Remember the melody, sing it again and again.",
    "Peter picked a peck of pickled peppers yesterday afternoon.",
    "Wonderful voices whisper soft syllables into the microphone.",
    "Can you hear the rhythm of the words in this sentence?"
)

$voices = (New-Object System.Speech.Synthesis.SpeechSynthesizer).GetInstalledVoices() | ForEach-Object { $_.VoiceInfo.Name }
$i = 0
foreach ($v in $voices) {
    foreach ($text in $sentences) {
        $synth = New-Object System.Speech.Synthesis.SpeechSynthesizer
        $synth.SelectVoice($v)
        $synth.Rate = 0
        $fmt = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(16000, [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen, [System.Speech.AudioFormat.AudioChannel]::Mono)
        $wav = Join-Path $OutDir ("tts_{0:D2}.wav" -f $i)
        $synth.SetOutputToWaveFile($wav, $fmt)
        $rows = New-Object System.Collections.Generic.List[string]
        $null = Register-ObjectEvent -InputObject $synth -EventName PhonemeReached -SourceIdentifier "ph$i" -Action {
            $e = $EventArgs
            $Event.MessageData.Add(("{0},{1},{2}" -f [int]$e.AudioPosition.TotalMilliseconds, [int]$e.Duration.TotalMilliseconds, [int][char]$e.Phoneme[0]))
        } -MessageData $rows
        $synth.Speak($text)
        Start-Sleep -Milliseconds 200
        Unregister-Event -SourceIdentifier "ph$i"
        $synth.SetOutputToNull()
        $synth.Dispose()
        Set-Content -Path ([IO.Path]::ChangeExtension($wav, ".phn")) -Value $rows -Encoding UTF8
        Write-Host ("{0}  {1}  {2} phonemes" -f $wav, $v, $rows.Count)
        $i++
    }
}
