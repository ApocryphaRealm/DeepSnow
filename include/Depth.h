#pragma once

// Deep Snow - the depth model. Three sources, one scale (% of a full blanket, which the band sliders are measured in):
//
//   * Snow Deformation (Community Shaders) - its public API reports the real snow depth under an actor in game units
//     (SnowDeformationAPI.h; resolved after kPostPostLoad). Converted to % by DepthMath.h. Used when [Depth] uSource is
//     0 (Auto) and the feature is installed and on, or 2 (Snow Deformation) - which falls back to our model while it is off.
//   * Dynamic Terrain Deformation 1.3+ (uSource 3, or Auto without Snow Deformation) - DTD writes the float behaviour-graph
//     variable NMN_SnowHeight on each actor near the player: the untouched snow surface above the actor's feet, in game
//     units (needs Behavior Data Injector; DTD ships the json). GetGraphVariableFloat returns false when it is not
//     declared, which is the availability test. Converted to % against a full blanket (FullDepthUnits: DTD's
//     SnowRaiseHeight, else fFullDepthUnits) by the same DepthMath.h function as Snow Deformation. DTD writes 0 outside its
//     actor range (576 units from the player, up to 2304 with EnableExtendedActorRange), so an actor farther than that
//     uses our own model instead of reading as bare ground.
//   * OUR OWN model (uSource 1, or Auto without either) - we estimate the depth:
//
//   depth % = 100 x row   x cover x (1 - packing x (1 - packedRemain)) x (1 + snowfall)      and 0 under a roof
//
//   row      the surface row's depth fraction (SNOW 1.0, TRAIL 0.35, OBJECT 0, OTHER 0 - [Depth] in the INI)
//   cover    snow cover under the feet from the land's blend layers (SNOW rows only; 0..1)
//   packing  the trail packing at that square from every actor's passes (Trails.h; 0..1)
//   snowfall the snowfall boost (0..fMax/100) while bDeepens is on
//
// 100 % is "a full untouched blanket", which in DTD's own terms is SnowRaiseHeight units (read from DTD's INI when it
// is installed, else fFullDepthUnits). ICE and ROAD are never deep: Ice is Slick owns ice,
// and roads are always exempt (no band, no drain; the optional road bonus is separate).

#include "Surface.h"

namespace depth
{
	enum class Source : int { kAuto = 0, kModel = 1, kSnowDeformation = 2, kDTD = 3 };  // uSource:Depth
	float RowFraction(surface::Kind a_kind);
	// The model, in % of a full blanket.
	float Percent(const surface::Reading& a_r, float a_packing, float a_snowfall);
	// 0 = no band, 1..5 = the deepest band whose threshold the depth reaches.
	int BandFor(float a_percent);
	// Units of a full blanket (DTD's SnowRaiseHeight when read, else fFullDepthUnits) - for showing units beside %.
	float FullDepthUnits();
	const char* FullDepthSource();  // "DTD", "INI" or "SnowDeformation"
	void ReadDTD();                 // once at data load: DTD's SnowRaiseHeight and actor range, if its INI is there
	float DTDRange();               // DTD's actor range around the player, game units (576 unless extended)
	bool DTDDeclaredSeen();         // NMN_SnowHeight has been found declared on some actor this session

	// Snow Deformation's API: resolved at kPostPostLoad, retried at kDataLoaded (rule 17). Read-only, any thread.
	void ResolveSnowDeformation(const char* a_when);
	bool SnowDeformationFound();   // the API resolved (Community Shaders carries the feature)
	bool SnowDeformationActive();  // found AND switched on right now
	// The source the settings resolve to before looking at an actor: kSnowDeformation when it is wanted and on, kDTD when
	// uSource is 3 or Auto without Snow Deformation (each actor still falls back to kModel when DTD has no reading for it,
	// see PercentFor), else kModel.
	Source ActiveSource();
	const char* SourceName(Source a_source);

	// One actor's reading: the depth and where it came from.
	struct Sample
	{
		float percent = 0.0F;          // % of a full blanket
		Source used = Source::kModel;  // kModel, kSnowDeformation or kDTD
		float sdUnits = -1.0F;         // Snow Deformation's raw reading, game units (-1 = not asked)
		bool dtdDeclared = false;      // NMN_SnowHeight is declared on this actor (only asked when DTD is the source)
		float dtdUnits = -1.0F;        // NMN_SnowHeight, game units (-1 = not read)
	};
	// The depth under an actor from the active source. a_distance: from the player (0 for the player), for DTD's range.
	Sample PercentFor(RE::Actor* a_actor, const surface::Reading& a_r, float a_packing, float a_snowfall, float a_distance);
}
