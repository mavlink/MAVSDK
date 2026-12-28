#pragma once

// Returns a random UDP and TCP port that nothing else is using.
//
// Every test needs to ask for its own ports instead of using fixed ones, so that several
// processes can run system tests at the same time.
int unused_port();
