Scriptname AudioHeadTest Hidden
; Testes manuais do AudioHead (pacote de testes). No console do jogo:
;   cgf "AudioHeadTest.T01_Caption"
; Cada teste mostra uma notificacao e grava em Papyrus.0.log (Debug.Trace).
; Piper: referencia 00002F1F (confira no console com: help piper 4).

Actor Function Piper() global
	Return Game.GetForm(0x00002F1F) as Actor
EndFunction

Function Report(string label, int h) global
	string cap = AudioHead.GetHandleCaption(h)
	Debug.Notification(label + ": h=" + h + " dur=" + AudioHead.GetHandleDuration(h) + " leg='" + cap + "'")
	Debug.Trace("[AudioHeadTest] " + label + " handle=" + h + " path=" + AudioHead.GetHandlePath(h) + " caption=" + cap)
EndFunction

; 1. WAV solto com legenda (portugues com acento) no jogador
Function T01_Caption() global
	Report("T01 wav+legenda", AudioHead.PlayFile("Sound\\FX\\AudioHeadTest\\Caption\\Fala.wav", Game.GetPlayer()))
EndFunction

; 2. WAV + LIP denso no jogador
Function T02_WavLip() global
	int h = AudioHead.PlayFileWithLipSync("Sound\\FX\\AudioHeadTest\\LipWav\\Fala.wav", Game.GetPlayer())
	Report("T02 wav+lip", h)
	Debug.Trace("[AudioHeadTest] T02 IsLipSyncActive=" + AudioHead.IsLipSyncActive(Game.GetPlayer()))
EndFunction

; 3. FUZ com LIP v1 esparso (PCM) na Piper
Function T03_FuzSparse() global
	Report("T03 fuz lip v1", AudioHead.PlayFileWithLipSync("Sound\\FX\\AudioHeadTest\\LipSparse\\Fala.fuz", Piper()))
EndFunction

; 4. FUZ com TOM3 (PCM) na Piper
Function T04_FuzTom3() global
	Report("T04 fuz tom3", AudioHead.PlayFileWithLipSync("Sound\\FX\\AudioHeadTest\\Tom3\\Fala.fuz", Piper()))
EndFunction

; 5. FUZ xWMA das amostras de diagnostico do usuario (se instaladas)
Function T05_UserXwma() global
	Report("T05 fuz xwma lip", AudioHead.PlayFileWithLipSync("Sound\\FX\\AudioHead\\FuzDiagnostic\\Speech.fuz", Piper()))
	Report("T05 fuz xwma tom3", AudioHead.PlayFileWithLipSync("Sound\\FX\\AudioHead\\Tom3Diagnostic\\Speech.fuz", Game.GetPlayer()))
EndFunction

; 6. Pasta: sorteio sem reposicao (4 arquivos; Sub\ nao entra)
Function T06_Folder() global
	int i = 0
	While i < 4
		int h = AudioHead.PlayFolder("Sound\\FX\\AudioHeadTest\\Folder", None, 1.0, "voice", "folder")
		Debug.Trace("[AudioHeadTest] T06 " + i + " -> " + AudioHead.GetHandlePath(h))
		Utility.Wait(1.4)
		i += 1
	EndWhile
	Debug.Notification("T06 concluido: veja Papyrus.0.log")
EndFunction

; 7. Slot por ator e SFX0
Function T07_SlotAndSfx() global
	Debug.Trace("[AudioHeadTest] T07 slot jogador=" + AudioHead.GetSlotForActor(Game.GetPlayer()))
	Report("T07 PlayVoice", AudioHead.PlayVoice(Game.GetPlayer(), "Combat"))
	Report("T07 PlaySFX", AudioHead.PlaySFX("Beep", None))
EndFunction

; 8. Canal: a segunda substitui a primeira
Function T08_Channel() global
	int a = AudioHead.PlayFile("Sound\\FX\\AudioHeadTest\\Long\\Fala.wav", None, 1.0, "voice", "teste")
	Utility.Wait(1.0)
	int b = AudioHead.PlayFile("Sound\\FX\\AudioHeadTest\\Caption\\Fala.wav", None, 1.0, "voice", "teste")
	Debug.Notification("T08 a ativo=" + AudioHead.IsHandlePlaying(a) + " b ativo=" + AudioHead.IsHandlePlaying(b))
EndFunction

; 9. Grupos: duck e volume multiplicam
Function T09_Groups() global
	int h = AudioHead.PlayFile("Sound\\FX\\AudioHeadTest\\Long\\Fala.wav", None, 1.0, "voice")
	Utility.Wait(2.0)
	AudioHead.DuckGroup("voice", 0.2)
	Debug.Notification("T09 duck 0.2")
	Utility.Wait(3.0)
	AudioHead.UnduckGroup("voice")
	AudioHead.SetGroupVolume("voice", 0.5)
	Debug.Notification("T09 volume 0.5")
	Utility.Wait(3.0)
	AudioHead.SetGroupVolume("voice", 1.0)
	AudioHead.StopGroup("voice")
	Debug.Notification("T09 parado: ativo=" + AudioHead.IsHandlePlaying(h))
EndFunction

; 10. Fala longa na Piper: afaste-se, pause (Pip-Boy/menu), descarregue a celula
Function T10_Spatial() global
	Report("T10 longa na Piper", AudioHead.PlayFileWithLipSync("Sound\\FX\\AudioHeadTest\\Long\\Fala.wav", Piper(), 1.0, "voice", "piper"))
EndFunction

; 11. Interromper e conferir restauracao
Function T11_Interrupt() global
	int h = AudioHead.PlayFileWithLipSync("Sound\\FX\\AudioHeadTest\\Long\\Fala.wav", Piper(), 1.0, "voice", "piper")
	Utility.Wait(2.0)
	Debug.Notification("T11 StopHandle=" + AudioHead.StopHandle(h) + " de novo=" + AudioHead.StopHandle(h) + " lip=" + AudioHead.IsLipSyncActive(Piper()))
EndFunction

; 12. Caminhos invalidos devem devolver 0
Function T12_Paths() global
	int a = AudioHead.PlayFile("..\\Fallout4.esm", None)
	int b = AudioHead.PlayFile("C:\\Windows\\Media\\tada.wav", None)
	int c = AudioHead.PlayFile("Sound\\FX\\AudioHeadTest\\naoexiste.wav", None)
	Debug.Notification("T12 " + a + " " + b + " " + c + " (esperado 0 0 0) existe=" + AudioHead.FileExists("Sound\\FX\\AudioHeadTest\\Caption\\Fala.wav"))
EndFunction

; 13. Olhar: jogador (3a pessoa) olha para a Piper durante a fala
Function T13_HeadTrack() global
	int h = AudioHead.PlayFile("Sound\\FX\\AudioHeadTest\\Long\\Fala.wav", Game.GetPlayer(), 1.0, "voice", "jogador")
	Debug.Notification("T13 TrackPlayerHead=" + AudioHead.TrackPlayerHead(h, Piper()))
EndFunction

; 14. Mapas de extensao
Function T14_Maps() global
	Debug.Trace("[AudioHeadTest] T14 stem=" + AudioHead.LookupAudioStem("F4SE\\Plugins\\AudioHead\\Test\\StemMap.toml", "Fallout4.esm/151446"))
	Debug.Trace("[AudioHeadTest] T14 marker=" + AudioHead.NearbyDiscoveryMarker("F4SE\\Plugins\\AudioHead\\Test\\Discovery.toml", "Fallout4.esm/3988", -79100.0, 90100.0, 7800.0))
	Debug.Notification("T14 concluido: veja Papyrus.0.log")
EndFunction

; 15. Amostras de diagnostico do usuario (instale a pasta Sound\FX\AudioHead\...)
Function T15_Diagnostics() global
	string base = "Sound\\FX\\AudioHead\\"
	Report("T15 amplitude (WAV sem LIP)", AudioHead.PlayFileWithLipSync(base + "LipDiagnostic\\Speech.wav", Piper(), 1.0, "voice", "diag"))
	Utility.Wait(8.5)
	Report("T15 WAV+LIP v1", AudioHead.PlayFileWithLipSync(base + "CurveDiagnostic\\Speech.wav", Piper(), 1.0, "voice", "diag"))
	Utility.Wait(8.5)
	Report("T15 FUZ LIP v1", AudioHead.PlayFileWithLipSync(base + "FuzDiagnostic\\Speech.fuz", Piper(), 1.0, "voice", "diag"))
	Utility.Wait(8.5)
	Report("T15 FUZ TOM3", AudioHead.PlayFileWithLipSync(base + "Tom3Diagnostic\\Speech.fuz", Piper(), 1.0, "voice", "diag"))
	Utility.Wait(8.5)
	Report("T15 FUZ modificadores (sobrancelhas)", AudioHead.PlayFileWithLipSync(base + "ModifierDiagnostic\\Speech.fuz", Piper(), 1.0, "voice", "diag"))
EndFunction

; 16. Lip no jogador e checagem de posse durante a fala
Function T16_PlayerLip() global
	int h = AudioHead.PlayFileWithLipSync("Sound\\FX\\AudioHead\\Tom3Diagnostic\\Speech.fuz", Game.GetPlayer(), 1.0, "voice", "jogador")
	Utility.Wait(1.0)
	Debug.Notification("T16 h=" + h + " IsLipSyncActive=" + AudioHead.IsLipSyncActive(Game.GetPlayer()))
EndFunction

; 17. Hello: por 30 s, consome reacoes do catalogo e reporta falante e quest
Function T17_HelloWatch() global
	int i = 0
	While i < 60
		int code = AudioHead.TakeHelloResponse()
		If code > 0
			Actor sp = AudioHead.GetHelloSpeaker()
			Debug.Notification("T17 reacao " + code + " de " + sp + " quest=" + AudioHead.GetHelloRequiredQuest())
			Debug.Trace("[AudioHeadTest] T17 reacao=" + code + " falante=" + sp + " quest=" + AudioHead.GetHelloRequiredQuest())
		EndIf
		Utility.Wait(0.5)
		i += 1
	EndWhile
	Debug.Notification("T17 fim")
EndFunction

; 18. Olhar ambiente durante falas vanilla (desliga com T18_AmbientOff)
Function T18_AmbientOn() global
	AudioHead.SetAmbientHeadTracking(true)
	Debug.Notification("T18 olhar ambiente ligado")
EndFunction

Function T18_AmbientOff() global
	AudioHead.SetAmbientHeadTracking(false)
	Debug.Notification("T18 olhar ambiente desligado")
EndFunction

Function StopAll() global
	AudioHead.StopAllAudio()
EndFunction
