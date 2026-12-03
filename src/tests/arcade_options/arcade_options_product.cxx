// PROTOTYPE (arcade_options/ArcadeOptions.hxx): product_rules_product.cxx's identity dressed as SFxT Ember for
// UiRenderArcadeOptionsTest: its name, its red theme (SFxT's SfxtProduct.cxx kTheme, copied), its 128 px faces, room
// faces that are picks. Nothing else reads it.

#include "../../common/ProductIdentity.hxx"
#include "EmbeddedBrand.hxx"

namespace {
const ember::LocaleOverlay NoLocaleOverlays[] = {{nullptr, nullptr}};
// SFxT Ember's look (SfxtProduct.cxx): Ember's theme in Street Fighter X Tekken's red.
constexpr ember::ShellTheme SfxtTheme = {
	0x141312, 0x191715, 0x211E1B, 0x382524, 0x3A201F, 0x592D2B, 0x443231, 0xFF9C8C, 0xF3EBDD, 0xB5A99B, 0xFF5C50, 0xFFAAA0, 0xA4CEA0,
	0x392827, 0x4A2725, 0x763230, 0x763F3D, 0x765350, 0xF3A08B, 0xF1C477,
	0x100F0E, 0x262020, 0x383030, 0xF2EBDE, 0x8C857A,
	4.f, 0.f, 0.f,
	0x443231, false, false, false,
	false,
};
constexpr ember::PictureShapes SfxtFaces = {128.f, 128.f, true};

constexpr ember::ProductIdentity RulesOn = {
	{
		"SFxT Ember",
		"SFxT Ember",
		"Street Fighter X Tekken",
		0xE5524C,
		sf4e::ui::brand::Pixels,
		sf4e::ui::brand::Size,
		L"brand/ember-menu-background.png",
		&SfxtTheme,
		nullptr,
		true,
		false,
		nullptr,
		nullptr,
		false,
		0,
		true,
		&SfxtFaces,
	},
	L"sf4e-product-rules-test",
	false,
	L"SF4EmberProductRulesTest",
	L"Local\\Ember.ProductRulesTest.",
	L"Local\\sf4e-product-rules-test-",
	L".sf4e-product-rules-test-tmp",
	"ember-product-rules-test",
	"usf4",
	"https://embernetplay.link/j#",
	"",
	"",
	"sf4-ember-product-rules-test-",
	L"sf4-product-rules-test-update-",
	L"sf4e-product-rules-test-updater-",
	L"sf4-product-rules-test-update.log",
	L"",
	L"",
	L"Sidecar.dll",
	L"SSFIV.exe",
	{"45760", L"Super Street Fighter IV - Arcade Edition", L""},
	L"",
	L"sf4e-product-rules-test.log",
	L"launcher.log",
	L"sf4e-product-rules-test-crash.log",
	L"sf4e-product-rules-test-crash-",
	NoLocaleOverlays,
	"*.emberreplay;*.usf4replay;*.emberpack",
};
}

namespace ember {
const ProductIdentity& Product() { return RulesOn; }
}
