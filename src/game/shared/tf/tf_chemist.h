//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Chemist (class B7). Concoctions and jet-boot helpers.
//
//=============================================================================
#ifndef TF_CHEMIST_H
#define TF_CHEMIST_H
#ifdef _WIN32
#pragma once
#endif

class CTFPlayer;

enum
{
	CHEM_POISON = 0,
	CHEM_REPULSION,
	CHEM_NITRIC,
	CHEM_NEUTRAL,
	CHEM_PROPULSION,
	CHEM_SALVE,
	CHEM_PUTTY,
	CHEM_JARATE,
	CHEM_MILK,
	CHEM_LUBRICANT,
	CHEM_TYPE_COUNT
};

// The chemistry menu and the four blueprint slots. Not the chemical count.
static const int CHEM_COUNT = 4;

// Thrown vial. One skin; the liquid tint is a material proxy of the concoction.
#define TF_WEAPON_CHEMIST_VIAL_MODEL	"models/weapons/chemist/vial/flask_chemist.mdl"

// Brew slot value when nothing is brewing. Fits in 3 bits.
#define CHEM_BREW_NONE 7

// m_nChemPacked:
//  0-1  selected concoction
//  2-4  brew slot (CHEM_BREW_NONE if idle)
//  5-16 uses, 3 bits each, CHEM_POISON .. CHEM_NEUTRAL (max 7)
// 17-18 previous selection, for the last-disguise swap
inline int ChemPack_Selected( int packed ) { return packed & 3; }
inline int ChemPack_Brew( int packed ) { return ( packed >> 2 ) & 7; }
inline int ChemPack_Uses( int packed, int slot )
{
	if ( slot < 0 || slot >= CHEM_COUNT )
		return 0;
	return ( packed >> ( 5 + slot * 3 ) ) & 7;
}
inline int ChemPack_Prev( int packed ) { return ( packed >> 17 ) & 3; }

inline int ChemPack_SetSelected( int packed, int slot )
{
	return ( packed & ~3 ) | ( slot & 3 );
}
inline int ChemPack_SetBrew( int packed, int slot )
{
	return ( packed & ~( 7 << 2 ) ) | ( ( slot & 7 ) << 2 );
}
inline int ChemPack_SetUses( int packed, int slot, int uses )
{
	if ( slot < 0 || slot >= CHEM_COUNT )
		return packed;
	if ( uses < 0 )
		uses = 0;
	if ( uses > 7 )
		uses = 7;
	const int shift = 5 + slot * 3;
	return ( packed & ~( 7 << shift ) ) | ( uses << shift );
}
inline int ChemPack_SetPrev( int packed, int slot )
{
	return ( packed & ~( 3 << 17 ) ) | ( ( slot & 3 ) << 17 );
}

float	ChemBrewSeconds( int slot );
int		ChemUsesPerBrew( int slot );
const char *ChemConcoctionName( int slot );

// Blueprint log names. menuSlot is 0..3 (pda slot 1..4). The stock chemical
// for a slot keeps the unsuffixed name; the copies that move it have _N.
int		ChemDefaultForMenuSlot( int menuSlot );
int		ChemTypeFromLogName( const char *pszLog );
const char *ChemBlueprintLogName( int chem, int menuSlot );
class CEconItemView;
class CEconItemDefinition;
// Jarate, Mad Milk, and their reskins. Not the cleaver or the gas passer.
bool	ChemDefIsJarFamily( const CEconItemDefinition *pDef );
int		ChemTypeFromItem( const CEconItemView *pItem );
int		ChemForMenuSlotItem( const CEconItemView *pItem, int menuSlot );

// VGUI image name (materials/vgui/<name>). The effects/ SpriteCards are particle
// sprites and do not draw in an ImagePanel. Neutralizer is the blank vial.
// Healing salve uses the green cross.
inline const char *ChemIconVguiImage( int slot, bool bRed )
{
	switch ( slot )
	{
	case CHEM_POISON:		return bRed ? "chemicon_poison_red" : "chemicon_poison_blu";
	case CHEM_REPULSION:	return "chemicon_repulsiongel";
	case CHEM_NITRIC:		return bRed ? "chemicon_nitricfluid_red" : "chemicon_nitricfluid_blu";
	case CHEM_NEUTRAL:		return bRed ? "chemicon_blank_red" : "chemicon_blank_blu";
	case CHEM_PROPULSION:	return "chemicon_propulsion_gel";
	case CHEM_SALVE:		return "chemicon_healingsalve";
	case CHEM_PUTTY:		return bRed ? "chemicon_power_putty_red" : "chemicon_power_putty_blu";
	case CHEM_JARATE:		return "chemicon_jarate";
	case CHEM_MILK:			return "chemicon_madmilk";
	case CHEM_LUBRICANT:	return bRed ? "chemicon_lubricant_red" : "chemicon_lubricant_blu";
	default:				return bRed ? "chemicon_poison_red" : "chemicon_poison_blu";
	}
}

// Vial liquid, splash, and drips. 0-255, same order as CHEM_*.
// Nitric matches the puddle (black). Neutralizer is white. Propulsion is the
// orange gel, not grease. Salve is green. Putty is Australium gold.
// Jarate is yellow. Milk is white. Lubricant matches the vial oil.
inline void ChemFluidColor( int slot, int &r, int &g, int &b )
{
	static const int s_rgb[CHEM_TYPE_COUNT][3] =
	{
		{ 179, 0, 226 },
		{ 0, 0, 255 },
		{ 0, 0, 0 },
		{ 255, 255, 255 },
		{ 255, 106, 0 },
		{ 60, 200, 60 },
		{ 231, 181, 59 },
		{ 255, 255, 64 },
		{ 245, 245, 245 },
		{ 246, 177, 0 },
	};
	if ( slot < 0 || slot >= CHEM_TYPE_COUNT )
	{
		r = g = b = 255;
		return;
	}
	r = s_rgb[slot][0];
	g = s_rgb[slot][1];
	b = s_rgb[slot][2];
}

#ifdef GAME_DLL
void	Chemist_Throw( CTFPlayer *pPlayer, int slot );
// Paint plus a splash. Neutralizing cleanses allies. The others coat enemies.
void	Chemist_Impact( CTFPlayer *pPlayer, const Vector &pos, const Vector &normal, int slot );
void	Chemist_AirblastDispel( CTFPlayer *pPyro );
#endif

#endif // TF_CHEMIST_H
