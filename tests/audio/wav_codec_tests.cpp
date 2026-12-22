// Exercise the actual WAV codec with a bounded in-memory filesystem.
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" {
#include "../../code/client/audio/codecs/snd_codec.h"
}

namespace {

using Bytes = std::vector<byte>;
Bytes file;
int cursor, fileLength, payloadOffset, failAt, maxPayloadRead;
int handles, allocations, hunkCalls, readLimit;
bool failedSeek;

#define CHECK( condition ) do { \
	if ( !( condition ) ) { \
		std::fprintf( stderr, "wav_codec_tests:%d: %s\n", __LINE__, #condition ); \
		std::abort(); \
	} \
} while ( false )

void Put( int offset, unsigned value, int bytes = 4 ) {
	for ( int i = 0; i < bytes; ++i ) file[offset + i] = static_cast<byte>( value >> ( i * 8 ) );
}

void Wave( int format, int width, int channels, const Bytes &data, bool extended = false ) {
	CHECK( handles == 0 && allocations == 0 );
	hunkCalls = maxPayloadRead = 0;
	failAt = readLimit = INT_MAX;
	failedSeek = false;
	payloadOffset = extended ? 68 : 44;
	file.assign( payloadOffset, 0 );
	file.insert( file.end(), data.begin(), data.end() );
	fileLength = static_cast<int>( file.size() );
	std::memcpy( file.data(), "RIFF", 4 );
	Put( 4, fileLength - 8 );
	std::memcpy( file.data() + 8, "WAVEfmt ", 8 );
	Put( 16, extended ? 40 : 16 );
	Put( 20, extended ? 0xfffe : format, 2 );
	Put( 22, channels, 2 );
	Put( 24, 22050 );
	Put( 28, 22050 * channels * width );
	Put( 32, channels * width, 2 );
	Put( 34, 8 * width, 2 );
	if ( extended ) {
		Put( 36, 22, 2 );
		Put( 38, 8 * width, 2 );
		Put( 44, format );
		const byte guid[]{ 0, 0, 16, 0, 128, 0, 0, 170, 0, 56, 155, 113 };
		std::memcpy( file.data() + 48, guid, sizeof( guid ) );
	}
	std::memcpy( file.data() + payloadOffset - 8, "data", 4 );
	Put( payloadOffset - 4, static_cast<unsigned>( data.size() ) );
}

void Reject() {
	snd_info_t info{};
	CHECK( !S_WAV_CodecLoad( "bad.wav", &info ) && !S_WAV_CodecOpenStream( "bad.wav" ) );
	CHECK( !handles && !allocations && !hunkCalls );
}

void CheckHeader() {
	Wave( 1, 2, 1, { 0, 0 } );
	for ( int n = 0; n < static_cast<int>( file.size() ); ++n ) {
		fileLength = n;
		Reject();
	}
	fileLength = static_cast<int>( file.size() );
	for ( int i : { 0, 8, 12, 36 } ) {
		file[i] ^= 1;
		Reject();
		file[i] ^= 1;
	}
	Put( 4, 36 ); // The samples are physically present but outside RIFF.
	Reject();
	Wave( 1, 2, 1, { 1, 2 }, true );
	for ( int i : { 36, 38, 46, 50, 59 } ) {
		file[i] ^= 1;
		Reject();
		file[i] ^= 1;
	}
	Wave( 1, 1, 2, {} );
	fileLength = 0x4000002c;
	Put( 4, fileLength - 8 );
	Put( 40, 0x40000000 ); // PCM8 stereo would expand beyond INT_MAX.
	Reject();
	Wave( 1, 2, 1, { 1, 2 } );
	file.insert( file.begin() + 12, { 'J', 'U', 'N', 'K', 1, 0, 0, 0, 12, 0 } );
	fileLength += 10;
	Put( 4, fileLength - 8 );
	failedSeek = true;
	Reject();
	failedSeek = false;
	auto *s = S_WAV_CodecOpenStream( "padded.wav" );
	CHECK( s && s->info.samples == 1 );
	S_WAV_CodecCloseStream( s );
}

void CheckSamples( int format, int width, int channels, const Bytes &data, const std::vector<short> &pcm ) {
	for ( bool extended : { false, true } ) {
		Wave( format, width, channels, data, extended );
		if ( format == 1 && width == 4 && extended ) Put( 38, 24, 2 );
		const int bytes = static_cast<int>( pcm.size() * sizeof( short ) );
		snd_info_t info{};
		void *loaded = S_WAV_CodecLoad( "sample.wav", &info );
		CHECK( loaded && info.size == bytes && info.width == 2 && info.channels == channels );
		CHECK( !std::memcmp( loaded, pcm.data(), bytes ) && hunkCalls == 1 && maxPayloadRead <= 12288 );
		Hunk_FreeTempMemory( loaded );

		readLimit = 3;
		auto *s = S_WAV_CodecOpenStream( "stream.wav" );
		CHECK( s && s->info.size == bytes );
		Bytes out( bytes + 2, 0x55 );
		CHECK( !S_WAV_CodecReadStream( s, -1, out.data() ) && !s->pos );
		CHECK( S_WAV_CodecReadStream( s, INT_MAX, out.data() + 1 ) == bytes );
		CHECK( !std::memcmp( out.data() + 1, pcm.data(), bytes ) && out.front() == 0x55 && out.back() == 0x55 );
		CHECK( !S_WAV_CodecReadStream( s, 2, out.data() ) && s->pos == bytes );
		S_WAV_CodecCloseStream( s );
	}
}

void CheckShortRead() {
	for ( int width : { 1, 2, 3 } ) {
		Wave( 1, width, 1, Bytes( width * 6, 0x42 ) );
		failAt = payloadOffset + 2 * width + ( width > 1 );
		snd_info_t info{};
		auto *loaded = static_cast<byte *>( S_WAV_CodecLoad( "short.wav", &info ) );
		CHECK( loaded );
		for ( int i = 0; i < info.size; ++i ) {
			CHECK( loaded[i] == ( i < 2 * info.width ? 0x42 : width == 1 ? 0x80 : 0 ) );
		}
		Hunk_FreeTempMemory( loaded );
		auto *s = S_WAV_CodecOpenStream( "short.wav" );
		CHECK( s );
		Bytes out( info.size, 0x55 );
		const int got = S_WAV_CodecReadStream( s, info.size, out.data() );
		CHECK( got == ( width == 1 ? 2 : width == 2 ? 5 : 4 ) && s->pos == got );
		CHECK( !S_WAV_CodecReadStream( s, info.size, out.data() ) && s->pos == got && out[got] == 0x55 );
		failAt = INT_MAX;
		CHECK( S_WAV_CodecReadStream( s, info.size, out.data() + got ) == info.size - got );
		for ( byte value : out ) CHECK( value == 0x42 );
		S_WAV_CodecCloseStream( s );
	}
}

} // namespace

extern "C" {
void QDECL Com_Printf( const char *, ... ) {}
#ifdef Q3_BIG_ENDIAN
short ShortSwap( short value ) {
	const unsigned bits = static_cast<unsigned short>( value );
	return static_cast<short>( ( bits >> 8 ) | ( bits << 8 ) );
}
#endif
int FS_FOpenFileRead( const char *, fileHandle_t *handle, qboolean ) {
	*handle = 1;
	cursor = 0;
	++handles;
	return fileLength;
}
void FS_FCloseFile( fileHandle_t ) { --handles; }
int FS_FTell( fileHandle_t ) { return cursor; }
int FS_Seek( fileHandle_t, long offset, fsOrigin_t origin ) {
	CHECK( origin == FS_SEEK_CUR && offset >= 0 && offset <= fileLength - cursor );
	if ( !failedSeek ) cursor += static_cast<int>( offset );
	return static_cast<int>( offset ); // Packed files report the requested distance.
}
int FS_Read( void *out, int count, fileHandle_t ) {
	CHECK( count >= 0 && count <= fileLength - cursor );
	if ( cursor >= failAt ) return -1;
	if ( cursor >= payloadOffset ) {
		maxPayloadRead = ( std::max )( maxPayloadRead, count );
		count = ( std::min )( count, readLimit );
	}
	count = ( std::min )( count, failAt - cursor );
	CHECK( count <= static_cast<int>( file.size() ) - cursor );
	std::memcpy( out, file.data() + cursor, count );
	cursor += count;
	return count;
}
void *Hunk_AllocateTempMemory( int size ) {
	CHECK( size >= 0 && size < 1000000 );
	++allocations;
	++hunkCalls;
	return std::malloc( size );
}
void Hunk_FreeTempMemory( void *p ) { std::free( p ); --allocations; }
#ifdef ZONE_DEBUG
void *Z_MallocDebug( int size, const char *, const char *, int ) {
#else
void *Z_Malloc( int size ) {
#endif
	++allocations;
	return std::calloc( 1, size );
}
void Z_Free( void *p ) { std::free( p ); --allocations; }
snd_stream_t *S_CodecUtilOpen( const char *name, snd_codec_t *codec ) {
	auto *s = new snd_stream_t{};
	s->codec = codec;
	s->length = FS_FOpenFileRead( name, &s->file, qtrue );
	return s;
}
void S_CodecUtilClose( snd_stream_t **stream ) {
	FS_FCloseFile( ( *stream )->file );
	delete *stream;
	*stream = nullptr;
}
}

int main() {
	CheckHeader();
	CheckSamples( 1, 1, 2, { 0, 128, 255, 127 }, { -32768, 0, 32512, -256 } );
	CheckSamples( 1, 2, 1, { 0, 128, 255, 127 }, { -32768, 32767 } );
	CheckSamples( 1, 4, 1, { 0, 0, 0, 128, 0, 255, 255, 127 }, { -32768, 32767 } );
	CheckSamples( 3, 4, 1, { 0, 0, 0, 63, 0, 0, 0, 191 }, { 16383, -16383 } );
	CheckSamples( 1, 3, 2, Bytes( 60000, 0x33 ), std::vector<short>( 20000, 0x3333 ) );
	CheckShortRead();
	CHECK( !handles && !allocations );
}
