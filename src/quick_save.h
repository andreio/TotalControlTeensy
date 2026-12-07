#pragma once

// Quick Save (main, perfLoops and a Save tile of perfUser): writes the live
// loops into the active preset, after asking where the save changes more
// than the loops that differ.
void quickSave();
// The Save function of a user view, held: the same without the question
// about a full scene. Returns whether it saved (it may have asked instead).
bool quickSaveByFoot();
