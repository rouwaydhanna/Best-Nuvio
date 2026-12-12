s=open('src/lang.c',encoding='utf-8').read()
a=s.index('static int orderOk = -1;')
b=s.index('  return s;\n}',s.index('const char *i18n(const char *s) {'))+len('  return s;\n}')
s=s[:a]+open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'lang_lookup.c')).read().rstrip('\n')+s[b:]
open('src/lang.c','w',encoding='utf-8').write(s)
h=open('src/lang.h',encoding='utf-8').read()
h=h.replace("// THE KEY IS PORTUGUESE ITSELF.","// THE CODE IS WRITTEN IN ENGLISH (since 1.6.31) and lang_tab_pt.h gives the\n// Portuguese for the Portuguese interface. The older lang_tab.h, keyed by\n// Portuguese, still translates texts that remain Portuguese in the code (and\n// Portuguese data) when the interface is English. History of that table:\n// THE KEY WAS PORTUGUESE ITSELF.")
h=h.replace("// Returns `s` translated when the language is English and the key exists;","// Returns `s` translated into the interface language when a table has it;")
open('src/lang.h','w',encoding='utf-8').write(h)
