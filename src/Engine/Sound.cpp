/*
 * Copyright 2010-2016 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */
#include "Sound.h"
#include "Options.h"
#include "Logger.h"
#include "Unicode.h"
#include "FileMap.h"

namespace OpenXcom
{

namespace
{
/// Channels 0-4 are reserved, with volumes of their own (Game::initAudio, Game::setVolume)
const int FIRST_SOUND_CHANNEL = 5;
/// The volume Game::setVolume gave the sound channels (-1: not yet)
int g_channelVolume = -1;
}

/**
 * Deletes the loaded sound content.
 */
void Sound::UniqueSoundDeleter::operator ()(Mix_Chunk* sound)
{
	Mix_FreeChunk(sound);
}

Sound::UniqueSoundPtr Sound::NewSound(Mix_Chunk* sound)
{
	return Sound::UniqueSoundPtr(sound);
}

/**
 * Loads a sound file from a specified filename.
 * @param filename Filename of the sound file.
 */
void Sound::load(const std::string &filename) {
	auto rw = FileMap::getRWops(filename);
	auto s = NewSound(Mix_LoadWAV_RW(rw, SDL_TRUE));
	if (!s)
	{
		Log(LOG_ERROR) << "Sound::load(" << filename << "): mix error=" << Mix_GetError();
	}

	//always overwrite
	_sound = std::move(s);
	_later.clear();
}

/**
 * Remembers a sound file to decode when the sound is first played.
 * @param filename Filename of the sound file.
 */
void Sound::loadLater(const std::string &filename)
{
	//always overwrite
	_sound.reset();
	_later = filename;
}

/**
 * Gets the sound's data, decoding the file of loadLater on the first call.
 * @return The data or nullptr.
 */
Mix_Chunk *Sound::chunk() const
{
	if (!_later.empty())
	{
		_sound = NewSound(Mix_LoadWAV_RW(FileMap::getRWops(_later), SDL_TRUE));
		if (!_sound)
		{
			Log(LOG_ERROR) << "Sound::load(" << _later << "): mix error=" << Mix_GetError();
		}
		_later.clear();
	}
	return _sound.get();
}

/**
 * Decodes the file of loadLater now, so that the first play (a shot in a dogfight) has no decoding in its frame (XP-000392).
 */
void Sound::warm() const
{
	if (!Options::mute)
	{
		// XP-000607: without lazyLoadResources the sound was decoded at the start, hours ago, with gigabytes of voice
		// packs beside it; its pages may be out of memory, and the first play would page them in. Read one byte a page now
		const Mix_Chunk *c = chunk();
		if (c && c->abuf)
		{
			volatile Uint8 sink = 0;
			for (Uint32 i = 0; i < c->alen; i += 4096)
			{
				sink = sink ^ c->abuf[i];
			}
			(void)sink;
		}
	}
}

/**
 * Loads a sound file from a specified rwops.
 * @param rw SDL_RWops of the sound data.
 */
void Sound::load(SDL_RWops *rw) {
	auto s = NewSound(Mix_LoadWAV_RW(rw, SDL_TRUE));
	if (!s)
	{
		Log(LOG_ERROR) << "Sound::load(data): mix error=" << Mix_GetError();
	}

	//always overwrite
	_sound = std::move(s);
	_later.clear();
}

/**
 * Starts a sound on a channel, a sound channel at the slider's volume. After a fade (playShot) SDL_mixer 1.2.12 leaves
 * the channel at the maximum or halfway through the fade (R-561), also when the faded sound ended or was halted during it
 * (XP-000662), so the volume is given at each start and not when the fade ends.
 * @param channel Use specified channel, -1 to use any channel
 * @param sound The sound's data.
 * @param loops Times to repeat it, -1 for ever.
 * @return The channel or -1.
 */
int Sound::playChunk(int channel, Mix_Chunk *sound, int loops)
{
	SDL_LockAudio();	// the mixer must not begin the sound before its volume is set
	const int chan = Mix_PlayChannel(channel, sound, loops);
	if (chan >= FIRST_SOUND_CHANNEL && g_channelVolume >= 0)
	{
		Mix_Volume(chan, g_channelVolume);
	}
	SDL_UnlockAudio();
	return chan;
}

/**
 * Plays the contained sound effect.
 * @param channel Use specified channel, -1 to use any channel
 */
void Sound::play(int channel, int angle, int distance) const
 {
	if (!Options::mute && chunk())
 	{
		int chan = playChunk(channel, _sound.get(), 0);
		if (chan == -1)
		{
			Log(LOG_WARNING) << Mix_GetError();
		}
		else if (Options::StereoSound)
		{
			if (!Mix_SetPosition(chan, angle, distance))
			{
				Log(LOG_WARNING) << Mix_GetError();
			}
		}
	}
}

/**
 * Plays the sound of a shot (XP-000400): with oxceHdShotCut the same sound of a shot before, still playing (a shotgun's
 * pump), fades out at once, so that it is not heard over this one. The shots keep their time; only the sound is cut.
 * @param angle Stereo position of the shot.
 */
void Sound::playShot(int angle) const
{
	Mix_Chunk *mine = Options::oxceHdShotCut && !Options::mute ? chunk() : nullptr;
	if (mine)
	{
		const int channels = Mix_AllocateChannels(-1);
		for (int c = FIRST_SOUND_CHANNEL; c < channels; ++c)
		{
			if (Mix_Playing(c) && Mix_GetChunk(c) == mine)
			{
				Mix_FadeOutChannel(c, 40);	// the volume it leaves on the channel: playChunk
			}
		}
	}
	play(-1, angle);
}

/**
 * Remembers the volume of the sound channels, as Game::setVolume has set it.
 * @param volume Volume from 0 to MIX_MAX_VOLUME.
 */
void Sound::setChannelVolume(int volume)
{
	g_channelVolume = volume;
}

/**
 * Stops all sounds playing.
 */
void Sound::stop()
{
	if (!Options::mute)
	{
		Mix_HaltChannel(-1);
	}
}

/**
 * Plays the contained sound effect repeatedly on the reserved ambience channel.
 */
void Sound::loop()
{
	if (!Options::mute && chunk() && Mix_Playing(3) == 0)
	{
		int chan = Mix_PlayChannel(3, _sound.get(), -1);
		if (chan == -1)
		{
			Log(LOG_WARNING) << Mix_GetError();
		}
	}
}

/**
 * Stops the contained sound from looping.
 */
void Sound::stopLoop()
{
	if (!Options::mute)
	{
		Mix_HaltChannel(3);
	}
}

}
