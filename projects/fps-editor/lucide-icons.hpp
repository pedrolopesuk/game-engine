#pragma once

// Lucide icon glyphs (ISC license, see LICENSES.md), subset into assets/lucide-icons.ttf.
// Generated from the Lucide codepoint table; each constant is the UTF-8 string of one
// private-use glyph rasterized into the UI atlas by ui::loadFonts.

#include <array>

namespace fps::editor::lucide {

inline constexpr const char *MousePointer2 = "\xee\x87\x82";            // U+E1C2
inline constexpr const char *Move3D = "\xee\x8b\xa4";                   // U+E2E4
inline constexpr const char *Rotate3D = "\xee\x8b\xa9";                 // U+E2E9
inline constexpr const char *Scale3D = "\xee\x8b\xaa";                  // U+E2EA
inline constexpr const char *Play = "\xee\x84\xbf";                     // U+E13F
inline constexpr const char *Pause = "\xee\x84\xb1";                    // U+E131
inline constexpr const char *Square = "\xee\x85\xaa";                   // U+E16A
inline constexpr const char *Save = "\xee\x85\x90";                     // U+E150
inline constexpr const char *RefreshCw = "\xee\x85\x88";                // U+E148
inline constexpr const char *Undo2 = "\xee\x8a\xa0";                    // U+E2A0
inline constexpr const char *Redo2 = "\xee\x8a\x9f";                    // U+E29F
inline constexpr const char *Plus = "\xee\x85\x80";                     // U+E140
inline constexpr const char *Eye = "\xee\x82\xbe";                      // U+E0BE
inline constexpr const char *EyeOff = "\xee\x82\xbf";                   // U+E0BF
inline constexpr const char *Camera = "\xee\x81\xa8";                   // U+E068
inline constexpr const char *Lock = "\xee\x84\x8e";                     // U+E10E
inline constexpr const char *LockOpen = "\xee\x84\x8f";                 // U+E10F
inline constexpr const char *Box = "\xee\x81\xa5";                      // U+E065
inline constexpr const char *Boxes = "\xee\x8b\x8f";                    // U+E2CF
inline constexpr const char *Folder = "\xee\x83\x9c";                   // U+E0DC
inline constexpr const char *FolderOpen = "\xee\x89\x86";               // U+E246
inline constexpr const char *File = "\xee\x83\x84";                     // U+E0C4
inline constexpr const char *ChevronRight = "\xee\x81\xb3";             // U+E073
inline constexpr const char *ChevronDown = "\xee\x81\xb1";              // U+E071
inline constexpr const char *ChevronUp = "\xee\x81\xb4";                // U+E074
inline constexpr const char *GripVertical = "\xee\x83\xae";             // U+E0EE
inline constexpr const char *Sun = "\xee\x85\xbb";                      // U+E17B
inline constexpr const char *Lightbulb = "\xee\x87\x81";                // U+E1C1
inline constexpr const char *Globe = "\xee\x83\xab";                    // U+E0EB
inline constexpr const char *Settings2 = "\xee\x89\x84";                // U+E244
inline constexpr const char *Wrench = "\xee\x86\xb0";                   // U+E1B0
inline constexpr const char *Palette = "\xee\x87\x9c";                  // U+E1DC
inline constexpr const char *Image = "\xee\x83\xb9";                    // U+E0F9
inline constexpr const char *SlidersHorizontal = "\xee\x8a\x99";        // U+E299
inline constexpr const char *LayoutGrid = "\xee\x84\x84";               // U+E104
inline constexpr const char *Layers = "\xee\x94\xad";                   // U+E52D
inline constexpr const char *Maximize2 = "\xee\x84\x96";                // U+E116
inline constexpr const char *Move = "\xee\x84\xa4";                     // U+E124
inline constexpr const char *ZoomIn = "\xee\x86\xb5";                   // U+E1B5
inline constexpr const char *Hand = "\xee\x87\x96";                     // U+E1D6
inline constexpr const char *Video = "\xee\x86\xa4";                    // U+E1A4
inline constexpr const char *Orbit = "\xee\x8f\xaa";                    // U+E3EA
inline constexpr const char *Axis3D = "\xee\x8b\xbd";                   // U+E2FD
inline constexpr const char *Cuboid = "\xee\x94\xa8";                   // U+E528
inline constexpr const char *User = "\xee\x86\x9e";                     // U+E19E
inline constexpr const char *Bot = "\xee\x86\xba";                      // U+E1BA
inline constexpr const char *Workflow = "\xee\x90\xa9";                 // U+E429
inline constexpr const char *Brain = "\xee\x8f\x89";                    // U+E3C9
inline constexpr const char *GitBranch = "\xee\x83\xa5";                // U+E0E5
inline constexpr const char *PanelsTopLeft = "\xee\x84\xaf";            // U+E12F
inline constexpr const char *ListTree = "\xee\x90\x8c";                 // U+E40C
inline constexpr const char *LayoutDashboard = "\xee\x87\x80";          // U+E1C0
inline constexpr const char *Terminal = "\xee\x86\x84";                 // U+E184
inline constexpr const char *Activity = "\xee\x80\xb8";                 // U+E038
inline constexpr const char *Search = "\xee\x85\x94";                   // U+E154
inline constexpr const char *X = "\xee\x86\xb1";                        // U+E1B1
inline constexpr const char *Check = "\xee\x81\xb0";                    // U+E070
inline constexpr const char *ScanLine = "\xee\x89\x97";                 // U+E257
inline constexpr const char *Crosshair = "\xee\x82\xb0";                // U+E0B0
inline constexpr const char *Volume2 = "\xee\x86\xaa";                  // U+E1AA
inline constexpr const char *Clapperboard = "\xee\x8a\x9a";             // U+E29A
inline constexpr const char *Monitor = "\xee\x84\xa0";                  // U+E120
inline constexpr const char *SkipBack = "\xee\x85\xa2";                 // U+E162
inline constexpr const char *SkipForward = "\xee\x85\xa3";              // U+E163
inline constexpr const char *Ruler = "\xee\x85\x8e";                    // U+E14E
inline constexpr const char *Magnet = "\xee\x8a\xb4";                   // U+E2B4
inline constexpr const char *Triangle = "\xee\x86\x91";                 // U+E191
inline constexpr const char *Sparkles = "\xee\x90\x96";                 // U+E416
inline constexpr const char *Tag = "\xee\x86\x82";                      // U+E182
inline constexpr const char *Bug = "\xee\x88\x8b";                      // U+E20B
inline constexpr const char *Flag = "\xee\x83\x96";                     // U+E0D6
inline constexpr const char *MapPin = "\xee\x84\x94";                   // U+E114
inline constexpr const char *Shapes = "\xee\x92\xb7";                   // U+E4B7
inline constexpr const char *Component = "\xee\x8a\xac";                // U+E2AC
inline constexpr const char *Package = "\xee\x84\xac";                  // U+E12C
inline constexpr const char *Database = "\xee\x82\xb1";                 // U+E0B1
inline constexpr const char *Blocks = "\xee\x93\xbe";                   // U+E4FE
inline constexpr const char *Cog = "\xee\x8c\x8a";                      // U+E30A
inline constexpr const char *MountainSnow = "\xee\x88\xb1";             // U+E231
inline constexpr const char *Focus = "\xee\x8a\x9d";                    // U+E29D
inline constexpr const char *MoveDiagonal = "\xee\x87\x83";             // U+E1C3
inline constexpr const char *Grid3x3 = "\xee\x83\xac";                  // U+E0EC
inline constexpr const char *Ellipsis = "\xee\x82\xba";                 // U+E0BA
inline constexpr const char *CircleDot = "\xee\x8d\x88";                // U+E348
inline constexpr const char *CodeXml = "\xee\x88\x85";                  // U+E205
inline constexpr const char *FileCode = "\xee\x83\x87";                 // U+E0C7
inline constexpr const char *ScrollText = "\xee\x91\xa3";               // U+E463
inline constexpr const char *BugPlay = "\xee\x94\x92";                  // U+E512
inline constexpr const char *SquareDashedMousePointer = "\xee\x94\x8d"; // U+E50D
inline constexpr const char *MousePointerClick = "\xee\x84\xa3";        // U+E123
inline constexpr const char *Scan = "\xee\x89\x96";                     // U+E256
inline constexpr const char *EyeClosed = "\xee\x98\xb2";                // U+E632
inline constexpr const char *ArrowUpDown = "\xee\x8e\x80";              // U+E380
inline constexpr const char *Tv = "\xee\x86\x94";                       // U+E194
inline constexpr const char *Earth = "\xee\x87\xb2";                    // U+E1F2
inline constexpr const char *SunMedium = "\xee\x8a\xb0";                // U+E2B0
inline constexpr const char *Cloud = "\xee\x82\x8c";                    // U+E08C
inline constexpr const char *Film = "\xee\x83\x94";                     // U+E0D4
inline constexpr const char *VideoOff = "\xee\x86\xa5";                 // U+E1A5
inline constexpr const char *CameraOff = "\xee\x81\xa9";                // U+E069
inline constexpr const char *Webcam = "\xee\x88\x84";                   // U+E204
inline constexpr const char *CircleHelp = "\xee\x82\x82";               // U+E082
inline constexpr const char *Info = "\xee\x83\xbe";                     // U+E0FE
inline constexpr const char *TriangleAlert = "\xee\x86\x92";            // U+E192
inline constexpr const char *OctagonAlert = "\xee\x84\xaa";             // U+E12A
inline constexpr const char *Grip = "\xee\x8e\xb4";                     // U+E3B4
inline constexpr const char *Scaling = "\xee\x8b\xab";                  // U+E2EB
inline constexpr const char *AlignJustify = "\xee\x81\x80";             // U+E040
inline constexpr const char *ListFilter = "\xee\x91\xa4";               // U+E464

inline constexpr std::array<unsigned short, 109> codepoints = {
    0xE1C2, 0xE2E4, 0xE2E9, 0xE2EA, 0xE13F, 0xE131, 0xE16A, 0xE150, 0xE148, 0xE2A0, 0xE29F,
    0xE140, 0xE0BE, 0xE0BF, 0xE068, 0xE10E, 0xE10F, 0xE065, 0xE2CF, 0xE0DC, 0xE246, 0xE0C4,
    0xE073, 0xE071, 0xE074, 0xE0EE, 0xE17B, 0xE1C1, 0xE0EB, 0xE244, 0xE1B0, 0xE1DC, 0xE0F9,
    0xE299, 0xE104, 0xE52D, 0xE116, 0xE124, 0xE1B5, 0xE1D6, 0xE1A4, 0xE3EA, 0xE2FD, 0xE528,
    0xE19E, 0xE1BA, 0xE429, 0xE3C9, 0xE0E5, 0xE12F, 0xE40C, 0xE1C0, 0xE184, 0xE038, 0xE154,
    0xE1B1, 0xE070, 0xE257, 0xE0B0, 0xE1AA, 0xE29A, 0xE120, 0xE162, 0xE163, 0xE14E, 0xE2B4,
    0xE191, 0xE416, 0xE182, 0xE20B, 0xE0D6, 0xE114, 0xE4B7, 0xE2AC, 0xE12C, 0xE0B1, 0xE4FE,
    0xE30A, 0xE231, 0xE29D, 0xE1C3, 0xE0EC, 0xE0BA, 0xE348, 0xE205, 0xE0C7, 0xE463, 0xE512,
    0xE50D, 0xE123, 0xE256, 0xE632, 0xE380, 0xE194, 0xE1F2, 0xE2B0, 0xE08C, 0xE0D4, 0xE1A5,
    0xE069, 0xE204, 0xE082, 0xE0FE, 0xE192, 0xE12A, 0xE3B4, 0xE2EB, 0xE040, 0xE464};

} // namespace fps::editor::lucide
