// Проба тикета 662: настоящий Sound.cpp, выстрелы одним звуком с oxceHdShotCut, ползунок почти на нуле.
#include "Engine/Sound.h"
#include "Engine/Options.h"
#include "Engine/Logger.h"
#include "Engine/FileMap.h"
#include <SDL.h>
#include <SDL_mixer.h>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace OpenXcom
{
namespace Options { bool mute = false, StereoSound = true, oxceHdShotCut = true; }
namespace CrossPlatform { void log(int, const std::ostringstream &s) { std::printf("log: %s\n", s.str().c_str()); } }
namespace FileMap { SDL_RWops *getRWops(const std::string &f) { return SDL_RWFromFile(f.c_str(), "rb"); } }
}
using namespace OpenXcom;

static void put(std::vector<unsigned char> &v, unsigned x, int bytes)
{
	for (int i = 0; i < bytes; ++i) v.push_back((x >> (8 * i)) & 255);
}

static std::vector<unsigned char> wav(int ms)
{
	const int n = 22050 * ms / 1000;
	std::vector<unsigned char> v;
	auto s = [&](const char *t) { v.insert(v.end(), t, t + 4); };
	s("RIFF"); put(v, 36 + n * 2, 4); s("WAVE"); s("fmt "); put(v, 16, 4);
	put(v, 1, 2); put(v, 1, 2); put(v, 22050, 4); put(v, 44100, 4); put(v, 2, 2); put(v, 16, 2);
	s("data"); put(v, n * 2, 4);
	for (int i = 0; i < n; ++i) put(v, (unsigned)((i / 20) % 2 ? 8000 : -8000) & 0xffff, 2);
	return v;
}

#undef main
int main(int argc, char **argv)
{
	const int slider = argc > 1 ? atoi(argv[1]) : 2;
	const int shots = argc > 2 ? atoi(argv[2]) : 200;
	const int halt = argc > 3 ? atoi(argv[3]) : 0; // каждые halt выстрелов - Sound::stop сразу после выстрела
	Options::oxceHdShotCut = argc > 4 ? atoi(argv[4]) != 0 : true;
	SDL_Init(SDL_INIT_AUDIO | SDL_INIT_TIMER);
	if (Mix_OpenAudio(22050, MIX_DEFAULT_FORMAT, 2, 1024)) { std::printf("open: %s\n", Mix_GetError()); return 1; }
	Mix_AllocateChannels(16);
	Mix_ReserveChannels(5);
	Mix_Volume(-1, slider);
	Sound::setChannelVolume(slider);
	srand(7);
	auto data = wav(400);
	Sound snd;
	snd.load(SDL_RWFromMem(data.data(), (int)data.size()));
	std::map<int, int> hist;
	int firstLoud = -1;
	for (int i = 0; i < shots; ++i)
	{
		snd.playShot(0);
		for (int c = 5; c < 16; ++c)
			if (Mix_Playing(c) && Mix_FadingChannel(c) == MIX_NO_FADING)
			{
				const int v = Mix_Volume(c, -1);
				hist[v]++;
				if (v > slider && firstLoud < 0) firstLoud = i;
			}
		if (halt && i % halt == 0) Sound::stop();
		SDL_Delay(300 + rand() % 160); // звук 400 мс: конец хвоста иногда попадает внутрь затухания
	}
	SDL_Delay(600);
	std::printf("slider %d, shots %d, halt %d, cut %d; first loud shot %d\nvolume at the start of a shot: ", slider, shots, halt, (int)Options::oxceHdShotCut, firstLoud);
	for (auto &p : hist) std::printf("[%d] x%d  ", p.first, p.second);
	std::printf("\nchannel volumes at the end: ");
	for (int c = 5; c < 16; ++c) std::printf("%d ", Mix_Volume(c, -1));
	std::printf("\n");
	Mix_CloseAudio();
	SDL_Quit();
	return 0;
}
