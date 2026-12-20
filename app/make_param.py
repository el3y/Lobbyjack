#!/usr/bin/env python3
"""Writes sce_sys/param.json, the PS5's description of the program. SPDX-License-Identifier: GPL-3.0-or-later"""
import json, re, sys
v = re.search(r'LP_RELEASE "(\d+)\.(\d+)(?:\.(\d+))?', open(sys.argv[1]).read()); i = re.search(r'LP_APP_ID\s+"(\w{9})"', open(sys.argv[1]).read())[1]
cid = f'UP9000-{i}_00-LANPARTY00000001'; assert len(cid) == 36
json.dump({"ageLevel": {"default": 0}, "applicationCategoryType": 0, "applicationDrmType": "free", "attribute": 0, "attribute2": 0, "attribute3": 524352, "conceptId": i[4:], "contentBadgeType": 1,
 "contentId": cid, "contentVersion": f'{int(v[1]):02}.{int(v[2]):03}.{int(v[3] or 0):03}', "downloadDataSize": 0, "gameIntent": {"permittedIntents": [{"intentType": "launchActivity"}]}, "kernel": {"flexibleMemorySize": 268435456},
 "localizedParameters": {"defaultLanguage": "en-US", "en-US": {"titleName": "Lobbyjack"}}, "masterVersion": "01.00", "pubtools": {"creationDate": "2026-12-16 00:00:00", "loudnessSnd0": "-28.00", "toolVersion": "2.00"},
 "requiredSystemSoftwareVersion": "0x0000000000000000", "sdkVersion": "0x0000000000000000", "titleId": i, "versionFileUri": ""}, open(sys.argv[2], 'w'), indent=2)
