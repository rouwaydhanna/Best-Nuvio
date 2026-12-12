p='tools/i18n-scan.py'; s=open(p,encoding='utf-8').read()
old='    txt = (RAIZ / "src/lang_tab.h").read_text(encoding="utf-8")\n'
new=old+'    # Both tables: English literals are keys of lang_tab_pt.h, Portuguese\n    # literals left in the code are keys of the older lang_tab.h.\n    txt += "\\n" + (RAIZ / "src/lang_tab_pt.h").read_text(encoding="utf-8")\n'
assert old in s; s=s.replace(old,new,1); open(p,'w',encoding='utf-8').write(s)
