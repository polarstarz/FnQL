/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.
Copyright (C) 2005 Stuart Dalton (badcdev@gmail.com)

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

extern "C" {
#include "../../client.h"
#include "snd_codec.h"
}

#include "../../client_cpp.h"

#include <algorithm>
#include <array>
#include <cstring>

using fnql::AllocateZoneMemory;
using fnql::FileRead;
using fnql::OpenFileRead;
using fnql::ScopedFileHandle;
using fnql::ScopedTempMemory;
using fnql::ScopedZoneMemory;

namespace {

// The rest of the sound pipeline only consumes 8/16-bit integer PCM, so
// 24/32-bit integer, 32-bit float and multichannel unsigned PCM8 sources
// are converted to 16-bit here.
constexpr int kWavFormatPCM = 0x0001;
constexpr int kWavFormatIEEEFloat = 0x0003;
constexpr int kWavFormatExtensible = 0xFFFE;

struct WavSourceFormat {
	int format = kWavFormatPCM;		// resolved format tag (extensible unwrapped)
	int width = 0;					// bytes per sample as stored in the file
	bool needsConversion = false;	// decoded to 16-bit PCM on read
};

// Stream-side conversion state stashed in snd_stream_t::ptr; the field stays
// null for sources that can be read straight through.
struct WavStreamState {
	int format;
	int width;
	// Retain a split source scalar if the filesystem stalls mid-read.
	byte pending[3];
	int pendingBytes;
};

// File lengths and filesystem read/seek counts use signed int. Keep each
// chunk within both the physical file and its declared RIFF container.
unsigned int WavLittleLong( const byte *p ) {
	return static_cast<unsigned int>( p[0] ) |
		( static_cast<unsigned int>( p[1] ) << 8 ) |
		( static_cast<unsigned int>( p[2] ) << 16 ) |
		( static_cast<unsigned int>( p[3] ) << 24 );
}

int WavLittleShort( const byte *p ) {
	return p[0] | ( static_cast<int>( p[1] ) << 8 );
}

struct WavReader {
	fileHandle_t file;
	int remaining;

	bool Read( void *buffer, int bytes ) {
		if ( bytes < 0 || bytes > remaining || FileRead( file, buffer, bytes ) != bytes ) {
			return false;
		}
		remaining -= bytes;
		return true;
	}

	bool Skip( int bytes ) {
		if ( bytes < 0 || bytes > remaining ) {
			return false;
		}
		if ( bytes ) {
			const int before = FS_FTell( file );
			// Loose files return zero on success; ZIP seeks return the offset.
			// Verify the resulting position as ZIP seeks can hide short reads.
			if ( before < 0 || before > 0x7fffffff - bytes ||
				FS_Seek( file, bytes, FS_SEEK_CUR ) < 0 || FS_FTell( file ) != before + bytes ) {
				return false;
			}
		}
		remaining -= bytes;
		return true;
	}
};

int S_FindRIFFChunk( WavReader &reader, const char *chunk ) {
	std::array<byte, 8> header{};
	while ( reader.remaining >= 8 ) {
		if ( !reader.Read( header.data(), 8 ) ) {
			return -1;
		}
		const unsigned int length = WavLittleLong( header.data() + 4 );
		if ( length > static_cast<unsigned int>( reader.remaining ) ) {
			return -1;
		}
		const int len = static_cast<int>( length );
		if ( std::memcmp( header.data(), chunk, 4 ) == 0 ) {
			// A final data payload may omit its unused pad byte. Padding is
			// required only when advancing to another chunk (including fmt).
			return len;
		}
		const int padding = len & 1;
		if ( padding > reader.remaining - len ) {
			return -1;
		}
		if ( !reader.Skip( len + padding ) ) {
			return -1;
		}
	}
	return -1;
}

/*
=================
S_ByteSwapRawSamples

If raw data has been loaded in little endian binary form, this must be done.
If raw data was calculated, as with ADPCM, this should not be called.
=================
*/
void S_ByteSwapRawSamples( int samples, int width, int s_channels, byte *data ) {
	if ( width != 2 ) {
		return;
	}
	if ( LittleShort( 256 ) == 256 ) {
		return;
	}

	// Header validation bounds the decoded byte count, including all channels.
	samples *= s_channels;

	// The stream destination is a byte buffer and may be unaligned.
	for ( int i = 0; i < samples; i++, data += 2 ) {
		const byte low = data[0];
		data[0] = data[1];
		data[1] = low;
	}
}

short ConvertWavSampleToPCM16( const byte *src, const WavSourceFormat &source ) {
	if ( source.format == kWavFormatPCM && source.width == 1 ) {
		return static_cast<short>( ( static_cast<int>( src[0] ) - 128 ) * 256 );
	}
	if ( source.format == kWavFormatIEEEFloat ) {
		unsigned int bits = static_cast<unsigned int>( src[0] ) |
			( static_cast<unsigned int>( src[1] ) << 8 ) |
			( static_cast<unsigned int>( src[2] ) << 16 ) |
			( static_cast<unsigned int>( src[3] ) << 24 );
		float value;
		std::memcpy( &value, &bits, sizeof( value ) );
		if ( !( value >= -1.0f ) ) {	// also catches NaN
			value = ( value < 0.0f ) ? -1.0f : 0.0f;
		} else if ( value > 1.0f ) {
			value = 1.0f;
		}
		return static_cast<short>( value * 32767.0f );
	}

	// For signed PCM, reduced precision in an extensible container is
	// left-aligned. The top two bytes always carry the 16-bit result.
	const byte *msb = src + source.width - 2;
	return static_cast<short>( msb[0] | ( msb[1] << 8 ) );
}

// A positive short read can split even one sample across filesystem reads.
int ReadWavPayload( fileHandle_t file, byte *destination, int requested ) {
	int total = 0;
	while ( total < requested ) {
		const int count = FileRead( file, destination + total, requested - total );
		if ( count <= 0 ) break;
		total += count;
	}
	return total;
}

// Use the same bounded scratch space for whole sounds and for music. All
// sizes returned to the caller are decoded bytes, including on a short read.
constexpr int kWavChunkBytes = 12288;

int ReadConvertedWav( fileHandle_t file, byte *output, int bytes, const WavSourceFormat &source,
	WavStreamState *state = nullptr ) {
	std::array<byte, kWavChunkBytes> chunk;
	const int capacity = kWavChunkBytes / source.width;
	int decoded = 0;
	while ( bytes - decoded >= 2 ) {
		const int samples = ( std::min )( ( bytes - decoded ) / 2, capacity );
		const int prefix = state ? state->pendingBytes : 0;
		if ( prefix ) std::memcpy( chunk.data(), state->pending, prefix );
		const int received = prefix + ReadWavPayload( file, chunk.data() + prefix, samples * source.width - prefix );
		const int count = received / source.width;
		if ( state ) {
			state->pendingBytes = received - count * source.width;
			if ( state->pendingBytes ) {
				std::memcpy( state->pending, chunk.data() + count * source.width, state->pendingBytes );
			}
		}
		for ( int i = 0; i < count; ++i ) {
			const short value = ConvertWavSampleToPCM16( chunk.data() + i * source.width, source );
			std::memcpy( output + decoded + 2 * i, &value, sizeof( value ) );
		}
		decoded += 2 * count;
		if ( count < samples ) break;
	}
	return decoded;
}

/*
=================
S_ReadRIFFHeader

Fills info with the decoded (8/16-bit PCM) stream description and source
with the on-disk sample format.
=================
*/
qboolean S_ReadRIFFHeader( fileHandle_t file, int fileLength, snd_info_t *info, WavSourceFormat *source ) {
	WavReader reader{ file, fileLength };
	std::array<byte, 12> riff{};
	if ( !reader.Read( riff.data(), 12 ) ||
		std::memcmp( riff.data(), "RIFF", 4 ) != 0 ||
		std::memcmp( riff.data() + 8, "WAVE", 4 ) != 0 ) {
		return qfalse;
	}
	const unsigned int riffLength = WavLittleLong( riff.data() + 4 );
	if ( riffLength < 4 || riffLength - 4 > static_cast<unsigned int>( reader.remaining ) ) {
		return qfalse;
	}
	reader.remaining = static_cast<int>( riffLength - 4 );

	const int fmtlen = S_FindRIFFChunk( reader, "fmt " );
	std::array<byte, 40> fmt{};
	if ( fmtlen < 16 || !reader.Read( fmt.data(), 16 ) ) {
		Com_Printf( S_COLOR_RED "ERROR: WAV fmt chunk is missing or truncated\n" );
		return qfalse;
	}
	int format = WavLittleShort( fmt.data() );
	const int channels = WavLittleShort( fmt.data() + 2 );
	const unsigned int rate = WavLittleLong( fmt.data() + 4 );
	const int bits = WavLittleShort( fmt.data() + 14 );
	int consumed = 16;
	if ( format == kWavFormatExtensible ) {
		if ( fmtlen < 40 || !reader.Read( fmt.data() + 16, 24 ) ) {
			Com_Printf( S_COLOR_RED "ERROR: WAV extensible format is truncated\n" );
			return qfalse;
		}
		const int extensionBytes = WavLittleShort( fmt.data() + 16 );
		if ( extensionBytes < 22 || extensionBytes > fmtlen - 18 ) {
			Com_Printf( S_COLOR_RED "ERROR: invalid WAV extension length\n" );
			return qfalse;
		}
		// PCM/IEEE float GUIDs share this suffix after the two-byte format
		// tag: xxxxxxxx-0000-0010-8000-00aa00389b71 (Windows SDK ksmedia.h).
		constexpr std::array<byte, 14> waveGuidSuffix{
			0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71
		};
		if ( std::memcmp( fmt.data() + 26, waveGuidSuffix.data(), waveGuidSuffix.size() ) != 0 ) {
			Com_Printf( S_COLOR_RED "ERROR: unsupported WAV subformat GUID\n" );
			return qfalse;
		}
		// WAVEFORMATEXTENSIBLE precision cannot exceed its sample container
		// (Microsoft ksmedia.h contract). Reduced PCM precision is left-aligned,
		// so the existing container-based conversion retains the correct scale.
		if ( WavLittleShort( fmt.data() + 18 ) > bits ) {
			Com_Printf( S_COLOR_RED "ERROR: WAV sample precision exceeds the container width\n" );
			return qfalse;
		}
		format = WavLittleShort( fmt.data() + 24 );
		consumed = 40;
	}
	if ( !reader.Skip( fmtlen - consumed + ( fmtlen & 1 ) ) ) {
		return qfalse;
	}
	const int blockAlign = WavLittleShort( fmt.data() + 12 );
	if ( ( format == kWavFormatPCM && bits != 8 && bits != 16 && bits != 24 && bits != 32 ) ||
		( format == kWavFormatPCM && bits == 32 && blockAlign != 4 * channels ) ||
		( format == kWavFormatIEEEFloat && bits != 32 ) ||
		( format != kWavFormatPCM && format != kWavFormatIEEEFloat ) ||
		channels <= 0 || channels > 32767 || rate == 0 || rate > 0x7fffffffu ) {
		Com_Printf( S_COLOR_RED "ERROR: unsupported WAV format %d, %d bits, %d channels at %u Hz, block size %d\n",
			format, bits, channels, rate, blockAlign );
		return qfalse;
	}

	const int dataSize = S_FindRIFFChunk( reader, "data" );
	if ( dataSize < 0 ) {
		Com_Printf( S_COLOR_RED "ERROR: WAV data chunk is missing or truncated\n" );
		return qfalse;
	}

	WavSourceFormat parsedSource;
	parsedSource.format = format;
	parsedSource.width = bits / 8;
	// RawSamples retains its legacy signed PCM8 stereo contract. WAV PCM8
	// is unsigned for every channel count, so normalize multichannel WAVs
	// here instead of changing the game-module/raw boundary.
	parsedSource.needsConversion = bits > 16 || ( bits == 8 && channels > 1 );
	snd_info_t parsed{};
	parsed.channels = channels;
	parsed.rate = static_cast<int>( rate );
	parsed.samples = dataSize / ( parsedSource.width * channels );
	parsed.width = parsedSource.needsConversion ? 2 : parsedSource.width;
	// PCM8 normalization expands samples; check before multiplying signed sizes.
	if ( parsed.samples > 0x7fffffff / ( parsed.width * channels ) ) {
		Com_Printf( S_COLOR_RED "ERROR: WAV decoded size exceeds the mixer limit\n" );
		return qfalse;
	}
	parsed.size = parsed.samples * parsed.width * channels;
	*info = parsed;
	*source = parsedSource;
	return qtrue;
}

} // namespace

// WAV codec
snd_codec_t wav_codec = {
	"wav",
	S_WAV_CodecLoad,
	S_WAV_CodecOpenStream,
	S_WAV_CodecReadStream,
	S_WAV_CodecCloseStream,
	nullptr
};

/*
=================
S_WAV_CodecLoad
=================
*/
extern "C" void *S_WAV_CodecLoad( const char *filename, snd_info_t *info ) {
	ScopedFileHandle file;
	const int fileLength = OpenFileRead( filename, file, qtrue );
	if ( !file ) {
		return nullptr;
	}

	WavSourceFormat source;
	if ( !S_ReadRIFFHeader( file.get(), fileLength, info, &source ) ) {
		Com_Printf( S_COLOR_RED "ERROR: Incorrect/unsupported format in \"%s\"\n",
			filename );
		return nullptr;
	}

	auto bufferStorage = ScopedTempMemory::Allocate( info->size );
	byte *buffer = bufferStorage.as<byte>();
	if ( !buffer ) {
		Com_Printf( S_COLOR_RED "ERROR: Out of memory reading \"%s\"\n",
			filename );
		return nullptr;
	}

	// FnQL keeps the registered sound's duration if the filesystem fails
	// after the header and physical extent have already been validated.
	if ( !source.needsConversion ) {
		const int bytesRead = FileRead( file.get(), buffer, info->size );
		int filled = bytesRead > 0 ? bytesRead : 0;
		if ( filled && filled < info->size ) {
			filled += ReadWavPayload( file.get(), buffer + filled, info->size - filled );
		}
		if ( filled < info->size ) {
			// A partial 16-bit scalar is not a valid sample.
			filled -= filled % info->width;
			std::memset( buffer + filled, info->width == 1 ? 0x80 : 0, info->size - filled );
		}
		S_ByteSwapRawSamples( info->samples, info->width, info->channels, buffer );
	} else {
		const int filled = ReadConvertedWav( file.get(), buffer, info->size, source );
		if ( filled < info->size ) {
			std::memset( buffer + filled, 0, info->size - filled );
		}
	}
	return bufferStorage.release();
}

/*
=================
S_WAV_CodecOpenStream
=================
*/
extern "C" snd_stream_t *S_WAV_CodecOpenStream( const char *filename ) {
	snd_stream_t *rv = S_CodecUtilOpen( filename, &wav_codec );
	if ( !rv ) {
		return nullptr;
	}

	WavSourceFormat source;
	if ( !S_ReadRIFFHeader( rv->file, rv->length, &rv->info, &source ) ) {
		S_CodecUtilClose( &rv );
		return nullptr;
	}

	if ( source.needsConversion ) {
		ScopedZoneMemory stateStorage = AllocateZoneMemory( sizeof( WavStreamState ), "WavStreamState", __FILE__, __LINE__ );
		auto *state = stateStorage.as<WavStreamState>();
		if ( !state ) {
			S_CodecUtilClose( &rv );
			return nullptr;
		}
		state->format = source.format;
		state->width = source.width;
		state->pendingBytes = 0;
		rv->ptr = stateStorage.release();
	}

	return rv;
}

/*
=================
S_WAV_CodecCloseStream
=================
*/
extern "C" void S_WAV_CodecCloseStream( snd_stream_t *stream ) {
	if ( stream->ptr != nullptr ) {
		Z_Free( stream->ptr );
		stream->ptr = nullptr;
	}
	S_CodecUtilClose( &stream );
}

/*
=================
S_WAV_CodecReadStream
=================
*/
extern "C" int S_WAV_CodecReadStream( snd_stream_t *stream, int bytes, void *buffer ) {
	if ( !stream || !buffer || bytes <= 0 || stream->pos < 0 || stream->pos >= stream->info.size ) {
		return 0;
	}
	bytes = ( std::min )( bytes, stream->info.size - stream->pos );
	auto *out = static_cast<byte *>( buffer );

	auto *state = static_cast<WavStreamState *>( stream->ptr );
	if ( state == nullptr ) {
		const int bytesRead = ReadWavPayload( stream->file, out, bytes );
		if ( bytesRead <= 0 ) {
			return 0;
		}
		stream->pos += bytesRead;
		// Swap every complete scalar sample, including an incomplete final frame.
		const int samples = bytesRead / stream->info.width;
		S_ByteSwapRawSamples( samples, stream->info.width, 1, static_cast<byte *>( buffer ) );
		return bytesRead;
	}

	const WavSourceFormat source{ state->format, state->width, true };
	const int decodedBytes = ReadConvertedWav( stream->file, out, bytes, source, state );
	stream->pos += decodedBytes;
	return decodedBytes;
}
