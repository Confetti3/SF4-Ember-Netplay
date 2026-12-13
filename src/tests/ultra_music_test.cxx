#include "../sf4e/sf4e__UltraMusic.hxx"

#include "test_support.hxx"
using namespace sf4e::ultra_music;

int main() {
	// Off in Training: both Ultras ready plays the stage's own track; the low
	// time track and the stage's own stay.
	CHECK(Track(UltrasTrack, true, false) == StageTrack);
	CHECK(Track(StageTrack, true, false) == StageTrack);
	CHECK(Track(2, true, false) == 2);
	// On, or outside Training, the game's choice is kept.
	for (int track = 0; track < 3; ++track) {
		CHECK(Track(track, true, true) == track);
		CHECK(Track(track, false, false) == track);
		CHECK(Track(track, false, true) == track);
	}
	return 0;
}
