#pragma once

// streams the world without a window and a GPU around several players, one of which drives the car, and checks that
// bodies stay on the ground over the borders of tiles, and that a round trip leaves as many regions, entities and
// materials as before. Prints what it did, false if something is wrong
bool RunWorldCheck();
