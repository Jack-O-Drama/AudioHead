Scriptname AudioHead Native Hidden
; AudioHead - API de audio externo para Fallout 4 Old Gen (1.10.163, F4SE 0.6.23).
; Detalhes em docs/API.md.
; Handles: > 0 em sucesso, 0 em falha. Caminhos sempre relativos a Data.

bool Function ReloadConfig() global native
int Function PlayVoiceFromSlot(string slot, string category, Actor akFollow, float volume = 1.0, string asGroup = "", string channel = "", bool blockLipSync = false) global native
int Function PlaySFX(string sfxName, Actor akFollow, float volume = 1.0, string asGroup = "sfx", string channel = "") global native
int Function PlayFile(string dataRelativePath, Actor akFollow, float volume = 1.0, string asGroup = "", string channel = "") global native
int Function PlayFolder(string dataRelativeFolder, Actor akFollow, float volume = 1.0, string asGroup = "", string channel = "") global native
bool Function IsHandlePlaying(int handle) global native
bool Function StopHandle(int handle) global native
float Function GetHandleDuration(int handle) global native
string Function GetHandlePath(int handle) global native
Function SetHandleVolume(int handle, float volume) global native
Function SetGroupVolume(string asGroup, float volume) global native
Function DuckGroup(string asGroup, float factor = 0.0) global native
Function UnduckGroup(string asGroup) global native
Function StopGroup(string asGroup) global native
Function StopAllAudio() global native
Function StopChannel(string channel) global native
bool Function FileExists(string path) global native
string Function NearbyDiscoveryMarker(string mapPath, string scope, float x, float y, float z) global native
string Function LookupAudioStem(string mapPath, string aliasKey) global native

bool Function IsGamePaused() global native

int Function PlayVoice(Actor akActor, string category, float volume = 1.0, string asGroup = "", string channel = "", bool blockLipSync = false) global native
string Function GetSlotForActor(Actor akActor) global native
int Function PlayFileWithLipSync(string dataRelativePath, Actor akFollow, float volume = 1.0, string asGroup = "", string channel = "") global native
bool Function IsLipSyncActive(Actor akActor) global native
string Function GetHandleCaption(int handle) global native
Function SetCaptionsEnabled(bool enable) global native
bool Function AreCaptionsEnabled() global native
bool Function TrackPlayerHead(int speechHandle, Actor target) global native
int Function PlayFolderWithLipSync(string dataRelativeFolder, Actor akFollow, float volume = 1.0, string asGroup = "", string channel = "") global native
int Function TakeHelloResponse() global native
bool Function TrackHelloSpeaker(int speechHandle) global native
Function SetAmbientHeadTracking(bool enabled) global native
int Function GetHelloRequiredQuest() global native
Actor Function GetHelloSpeaker() global native
