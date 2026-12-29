# Asset provenance

Every image, icon and font the shells bundle or reference. The other shell branches add their own sections; merge as a union.

## Windows (`shells/windows/NightWord`)

| Files | Origin | License |
|---|---|---|
| `Assets/Logo.png`, `SmallLogo.png`, `StoreLogo.png`, `WideLogo.png` | Original: a white N on an indigo rounded square, drawn by `Assets/make_assets.py`; run it to regenerate them. No third-party artwork. | MIT, as the repository |
| `Assets/Fonts/Carlito-Regular.ttf`, `-Bold.ttf`, `-Italic.ttf`, `-BoldItalic.ttf` | Google Fonts repository, commit `605c9f29dd5770762bd7ee8ea8ac4ae7664b2b7b`, `ofl/carlito/`, unmodified; the same files as `core/fonts` | SIL OFL 1.1, `Assets/Fonts/OFL.txt` |
| Toolbar icons `Save`, `Undo`, `Redo`, `Paste`, `Cut`, `Copy`, `Bold`, `Italic`, `Underline` | Not bundled. `SymbolIcon` draws them from the system's symbol font at run time. | Part of Windows |

SHA-256 of the fonts:

| File | SHA-256 |
|---|---|
| Carlito-Regular.ttf | `f6418f708baede9789daef5d458c0f53d2a888af9820e8062934e504fedc6595` |
| Carlito-Bold.ttf | `bb5d20f79b82599ec72983597437373a80f2d2085fa91fc144fd74e876a594db` |
| Carlito-Italic.ttf | `0b019225e58d702bfedcbd35c21696769f8ee115cb6343f84c2f240312450d1c` |
| Carlito-BoldItalic.ttf | `b32928186c119599e03ca6a1ffc680fdcb7fac95772f4b95d989cf6cd3861517` |
| OFL.txt | `58402f82a7c332a700294988fe7554fbb0a63a8d27ccc1ee3bbc640311990a00` |

Third-party notices that ship in the package: `shells/windows/NightWord/Licenses/`.
