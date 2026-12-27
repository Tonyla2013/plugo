#pragma once
// Jazyk firmwaru se volí při sestavení (PLUGO_LANG=en → -DPLUGO_LANG_EN, viz extra_script.py).
// L("česky", "English") vybere text už při překladu — v binárce je jen jeden jazyk.
#if defined(PLUGO_LANG_EN)
#define L(cs, en) en
#else
#define L(cs, en) cs
#endif
