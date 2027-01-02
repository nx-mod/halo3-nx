// essentials - from the menu to Warthog Launch and back.
//
// On the disc each is a program, and one asks the console to start the other (XamLoaderLaunchTitle), with a few bytes for it
// (XamLoaderSetLaunchData). Here one NRO holds both, and a run of the app is of one of them: the app notes which comes next and
// reloads, in the same process (sdk/docs/site/pages/app/app-lifecycle.md, "Reload").
#pragma once

#include <string>

namespace essentials::next_program {

/** The title ended. True: it asked for another program, which is noted. */
bool Note();

/** The program to start, such as "h3_warthog.xex", or empty if none was noted. */
std::string Take();

/** Gives the program now starting what the one before it left for it. Once the title is loaded. */
void GiveLaunchData();

}  // namespace essentials::next_program
