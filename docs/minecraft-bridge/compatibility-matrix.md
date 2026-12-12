> Обновление 18.10.2026: настоящий NeoForge-клиент загрузил весь профиль с 73 неизменёнными JAR. В стенде с client + companion ModList содержит 104 записи; ранее клиентский профиль без companion содержал 103. В NoContent проверены вывод мира, ввод, инвентарь и разрешённые способности companion. Это не индивидуальная приёмка каждого мода. Найденные ошибки ресурсов и незакрытые проверки: [validation.md](validation.md).

# winterF: матрица совместимости

Независимый статический аудит. Ни один JAR не изменён. Наличие метаданных не доказывает загрузку.
Выбран путь Java runtime: оригинальные моды исполняет NeoForge, C++ не имитирует их регистрацию.
Фактически выбранные вложения появятся только после успешного запуска загрузчика.

| JAR / modId | Данные из файла | Стратегия / текущий результат |
|---|---|---|
| `FallingTree-1.21.1-1.21.1.11.jar`<br>fallingtree 1.21.1.11, fallingtree 1.21.1.11 | models=0, textures=0, network hints=12, screens=1; license=LGPL-3.0; LGPL-3.0; LGPL-3.0 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `skinlayers3d-neoforge-1.11.3-mc1.21.1.jar`<br>skinlayers3d 1.11.3, skinlayers3d 1.11.3 | models=0, textures=0, network hints=0, screens=2; license=tr7zw Protective License; tr7zw Protective License | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `Quick Skin - NeoForge - 1.21.1-3.1.1.jar`<br>quickskin 3.1.1 | models=0, textures=68, network hints=91, screens=24; license=All Rights Reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `letsdo-bakery-neoforge-2.1.10.jar`<br>bakery 2.1.10 | models=249, textures=235, network hints=2, screens=0; license=Custom | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `letsdo-brewery-neoforge-2.1.13.jar`<br>brewery 2.1.13 | models=216, textures=312, network hints=1, screens=0; license=Custom | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `letsdo-farm_and_charm-neoforge-1.1.28.jar`<br>farm_and_charm 1.1.28 | models=665, textures=493, network hints=6, screens=3; license=Custom | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `letsdo-furniture-neoforge-1.1.8.jar`<br>furniture 1.1.8 | models=1538, textures=1381, network hints=3, screens=4; license=Custom | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `ImmediatelyFast-NeoForge-1.6.14+1.21.1.jar`<br>immediatelyfast 1.6.14+1.21.1 | models=0, textures=0, network hints=0, screens=3; license=LGPL-3.0-or-later | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `modernfix-neoforge-5.27.26+mc1.21.1.jar`<br>modernfix 5.27.26+mc1.21.1 | models=0, textures=2, network hints=3, screens=14; license=GNU LGPL 3.0 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `SnowRealMagic-1.21.1-NeoForge-12.2.3.jar`<br>snowrealmagic ${file.jarVersion} | models=27, textures=11, network hints=4, screens=0; license=MIT | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `epicterrain-0.1.4.jar`<br>mr_epicterrain 0.1.4, mr_epicterrain 0.1.4 | models=0, textures=0, network hints=0, screens=0; license=LicenseRef-All-Rights-Reserved; LicenseRef-All-Rights-Reserved; LicenseRef-All-Rights-Reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `worldgenfeaturefix-neoforge-1.21-1.0.1.jar`<br>worldgenfeaturefix 1.0.1 | models=0, textures=0, network hints=0, screens=1; license=CC0-1.0 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `chefsdelight-1.0.6.jar`<br>chefsdelight 1.0.6 | models=0, textures=6, network hints=0, screens=0; license=MIT | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `entityculling-neoforge-1.11.3-mc1.21.1.jar`<br>entityculling 1.11.3, entityculling 1.11.3 | models=0, textures=0, network hints=0, screens=3; license=tr7zw Protective License; tr7zw Protective License | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `jei-1.21.1-neoforge-19.64.0.453.jar`<br>jei 19.64.0.453 | models=0, textures=74, network hints=42, screens=14; license=The MIT License (MIT) | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `letsdo-vinery-neoforge-1.5.5.jar`<br>vinery 1.5.5 | models=431, textures=291, network hints=0, screens=3; license=Custom | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `mezz_config-1.21.1-neoforge-0.6.8-standalone.jar`<br>container / see lock | models=0, textures=0, network hints=0, screens=0; license= | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `xaeroworldmap-neoforge-1.21.1-1.47.0.jar`<br>xaeroworldmap 1.47.0 | models=0, textures=5, network hints=13, screens=19; license=All Rights Reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `AsyncParticles-21.1.4.7+1.21.1.jar`<br>asyncparticles 21.1.4.7 | models=0, textures=0, network hints=0, screens=11; license=LGPL-3.0; LGPL-3.0 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `tacz-neoforge-1.21.1-1.1.8-hotfix-r7.jar`<br>tacz 1.1.8-hotfix-r7 | models=29, textures=866, network hints=44, screens=12; license=GPL3 / CC BY-NC-ND 4.0 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `voicechat-neoforge-1.21.1-2.6.24.jar`<br>voicechat 1.21.1-2.6.24, voicechat_api 2.6.24 | models=0, textures=93, network hints=77, screens=26; license=All rights reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `yet_another_config_lib_v3-3.8.2+1.21.1-neoforge.jar`<br>yet_another_config_lib_v3 3.8.2+1.21.1-neoforge | models=0, textures=5, network hints=6, screens=6; license=LGPL-3.0-or-later | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `zombieawareness-neoforge-1.21.0-1.13.2.jar`<br>zombieawareness 1.21.0-1.13.2 | models=0, textures=3, network hints=1, screens=0; license=All Rights Reserved; All Rights Reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `zume-1.2.2.jar`<br>zume 1.2.2, zume 1.2.2 | models=0, textures=0, network hints=0, screens=1; license=OSL-3.0; OSL-3.0; OSL-3.0 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `letsdo-herbalbrews-neoforge-1.1.4.jar`<br>herbalbrews 1.1.4 | models=121, textures=127, network hints=0, screens=1; license=All Rights Reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `letsdo-meadow-neoforge-1.4.9.jar`<br>meadow 1.4.9 | models=649, textures=370, network hints=0, screens=1; license=Custom | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `lexiconfig-neoforge-1.4.21-novel.jar`<br>lexiconfig 1.4.21-novel | models=0, textures=0, network hints=0, screens=0; license=GNU GPLv3 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `libIPN-neoforge-1.21.1-6.6.3.jar`<br>libipn 6.6.3 | models=0, textures=1, network hints=0, screens=43; license=AGPL-3 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `lithium-neoforge-0.15.4+mc1.21.1.jar`<br>lithium 0.15.4+mc1.21.1 | models=0, textures=0, network hints=2, screens=12; license=LGPL-3.0-only | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `mcpskins-1.1.2-neoforge-1.21.1.jar`<br>mcpskins 1.1.2-neoforge-1.21.1 | models=1, textures=28, network hints=17, screens=10; license=MIT | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `moredelight-26.05.20a-1.21-neoforge.jar`<br>moredelight 26.05.20a-1.21-neoforge | models=36, textures=41, network hints=0, screens=0; license=MIT | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `resourcefulconfig-neoforge-1.21-3.0.11.jar`<br>resourcefulconfig 3.0.11 | models=0, textures=33, network hints=1, screens=7; license=MIT | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `servercore-neoforge-1.5.19+1.21.1.jar`<br>servercore 1.5.19+1.21.1 | models=0, textures=0, network hints=15, screens=0; license=MIT | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `snowy-neoforge-3.0.0.jar`<br>snowy 3.0.0 | models=0, textures=0, network hints=0, screens=0; license=LGPL-3.0-only | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `sodium-extra-neoforge-0.9.4+mc1.21.1.jar`<br>sodium_extra 0.9.4+mc1.21.1 | models=0, textures=2, network hints=0, screens=4; license=LGPLv3 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `sodium-neoforge-0.8.13+mc1.21.1.jar`<br>sodium 0.8.13+mc1.21.1 | models=0, textures=0, network hints=0, screens=1; license=Polyform-Shield-1.0.0 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `soundattract-6.3.8d.jar`<br>soundattract 6.3.8d | models=0, textures=0, network hints=8, screens=0; license=GPL-3.0-only | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `sound-physics-remastered-neoforge-1.21.1-1.5.1.jar`<br>sound_physics_remastered 1.21.1-1.5.1 | models=0, textures=0, network hints=1, screens=0; license=GPL | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `appleskin-neoforge-mc1.21-3.0.9.jar`<br>appleskin ${file.jarVersion} | models=0, textures=2, network hints=3, screens=0; license=The Unlicense | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `architectury-13.0.11-neoforge.jar`<br>architectury 13.0.11 | models=0, textures=0, network hints=34, screens=29; license=GNU LGPLv3 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `balm-neoforge-1.21.1-21.0.66.jar`<br>balm 21.0.66 | models=0, textures=0, network hints=14, screens=58; license=All Rights Reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `cloth-config-15.0.140-neoforge.jar`<br>cloth_config 15.0.140 | models=0, textures=3, network hints=0, screens=54; license=GNU LGPLv3 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `copycats-3.0.9+mc.1.21.1-neoforge.jar`<br>copycats 3.0.9+mc.1.21.1-neoforge | models=93, textures=9, network hints=3, screens=1; license=All Rights Reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `coroutil-neoforge-1.21.0-1.3.8.jar`<br>coroutil 1.21.0-1.3.8 | models=0, textures=0, network hints=0, screens=0; license=All Rights Reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `create_cold_sweat-1.1.2.jar`<br>create_cold_sweat 1.1.2 | models=0, textures=0, network hints=0, screens=1; license=All Rights Reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `create-1.21.1-6.0.10.jar`<br>create 6.0.10 | models=2804, textures=1307, network hints=137, screens=100; license=Read attached LICENSE.md | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `createdeco-2.1.3.jar`<br>createdeco 2.1.3 | models=1359, textures=590, network hints=0, screens=5; license=All Rights Reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `curios_for_ammo_box-1.21.1-1.2.0.jar`<br>curios_for_ammo_box 1.2.0, ${mod_id} ${mod_version} | models=0, textures=1, network hints=0, screens=0; license=GNU GPL 3.0; ${mod_license} | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `delightlib-26.05.18-1.21-neoforge.jar`<br>delightlib 26.05.18-1.21-neoforge | models=0, textures=0, network hints=0, screens=0; license=MIT | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `ferritecore-7.0.3-neoforge.jar`<br>ferritecore 7.0.3 | models=0, textures=0, network hints=0, screens=1; license=MIT | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `iris-neoforge-1.8.14-beta.1+mc1.21.1.jar`<br>iris 1.8.14-beta.1+mc1.21.1 | models=0, textures=4, network hints=1, screens=28; license=LGPL-3.0-only | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `kotlinforforge-5.12.0-all.jar`<br>container / see lock | models=0, textures=0, network hints=0, screens=0; license= | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `lambdynamiclights-4.8.11+1.21.1.jar`<br>lambdynlights 4.8.11+1.21.1 | models=0, textures=0, network hints=0, screens=3; license=Lambda License; Lambda License | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `letmedespawn-1.21.x-neoforge-1.5.0.jar`<br>letmedespawn 1.5.0 | models=0, textures=0, network hints=0, screens=0; license=GNU LGPL 3.0 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `MouseTweaks-neoforge-mc1.21-2.26.1.jar`<br>mousetweaks 2.26.1 | models=0, textures=0, network hints=0, screens=8; license=BSD-3-Clause | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `MTS Official Pack-1.21.1-V29.jar`<br>mtsofficialpack 29, mtsofficialpack 29 | models=547, textures=1762, network hints=0, screens=0; license=All rights reserved; All rights reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `OAmP-1.21.1-V3.jar`<br>oamp 3, oamp 3 | models=165, textures=405, network hints=0, screens=0; license=All rights reserved; All rights reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `R.A.G.E 3.0_beta2_1.16.5-26.1.jar`<br>blockyragecivil 27, blockyrageaftermarket 27, blockyrageemergency 27, blockyrageheavy 27, blockyrageother 27, blockyragestock 27, blockyragecivil 27, blockyrageaftermarket 27, blockyrageemergency 27, blockyrageheavy 27, blockyrageother 27, blockyragestock 27 | models=454, textures=413, network hints=0, screens=0; license=All rights reserved; All rights reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `ScalableLux-neoforge-0.3.0-alpha.0.8-all.jar`<br>scalablelux 0.3.0-alpha.0.8+1.21.1 | models=0, textures=0, network hints=1, screens=0; license=LGPL-3.0-only | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `Toadlib-1.3.2-1.21-1.21.1.jar`<br>toadlib 1.3.2 | models=0, textures=48, network hints=2, screens=32; license=LGPLV3 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `UndeadNights-2.3.1-NeoForge-mc1.21.jar`<br>undeadnights 2.3.1-NeoForge-mc1.21 | models=4, textures=3, network hints=0, screens=0; license=All Rights Reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `Almanac-1.21.1-2-neoforge-1.5.2.jar`<br>almanac 1.5.2 | models=0, textures=0, network hints=0, screens=0; license=GNU LGPL 3.0 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `ColdSweat-2.4.3.1.jar`<br>cold_sweat 2.4.3.1 | models=78, textures=203, network hints=108, screens=25; license=GNU General Public License v3.1 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `CreateNumismatics-1.1.0+neoforge-mc1.21.1.jar`<br>numismatics 1.1.0+neoforge-mc1.21.1 | models=74, textures=121, network hints=26, screens=72; license=LGPL | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `FarmersDelight-1.21.1-1.3.4.jar`<br>farmersdelight 1.3.4 | models=369, textures=430, network hints=6, screens=10; license=MIT License | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `Immersive Vehicles-1.21.1-24.0.0.jar`<br>mts ${file.jarVersion} | models=29, textures=299, network hints=72, screens=7; license=All rights reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `InventoryProfilesNext-neoforge-1.21.1-2.2.5.jar`<br>inventoryprofilesnext 2.2.5 | models=0, textures=6, network hints=2, screens=71; license=AGPL-3 | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `Kiwi-1.21.1-NeoForge-15.8.7.jar`<br>kiwi ${file.jarVersion} | models=0, textures=4, network hints=39, screens=15; license=MIT | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `orva_alarms-4.2-neoforge-1.21.1.jar`<br>orva_alarms 4.2 | models=39, textures=35, network hints=3, screens=8; license=Not specified | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `baguettelib-1.21.1-NeoForge-2.0.7.jar`<br>baguettelib 2.0.7 | models=0, textures=2, network hints=17, screens=8; license=MIT | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `curios-neoforge-9.5.1+1.21.1.jar`<br>curios 9.5.1+1.21.1 | models=0, textures=23, network hints=27, screens=9; license=LGPL-3.0-or-later | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `gravestonecurioscompat-1.21.1-NeoForge-4.2.0.jar`<br>gravestonecurioscompat 4.2.0 | models=0, textures=0, network hints=0, screens=0; license=MIT | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |
| `gravestone-neoforge-1.21.1-1.0.40.jar`<br>gravestone 1.21.1-1.0.40 | models=3, textures=4, network hints=0, screens=9; license=All rights reserved | Runtime; общий профиль загружен; отдельные каналы и игровая семантика **не проверены** |


## FallingTree-1.21.1-1.21.1.11.jar
SHA-256: `b07cb3fe67d1f3bb66daf8836373614153790cfaa8c64fadbf53479d1b33cc54`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `fallingtree: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `fallingtree: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `fallingtree: {'modId': 'cloth-config', 'type': 'optional', 'versionRange': '[15.0.0,)', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `fallingtree: {'modId': 'forge', 'mandatory': True, 'versionRange': '[52,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `fallingtree: {'modId': 'minecraft', 'mandatory': True, 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `fallingtree: {'modId': 'cloth-config', 'mandatory': False, 'versionRange': '[15.0.0,)', 'ordering': 'NONE', 'side': 'CLIENT'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## skinlayers3d-neoforge-1.11.3-mc1.21.1.jar
SHA-256: `af7dcd6c6a40793adc0f7e57dd8fcc04c9e9bdf9c8ffa4efeb36e22d8b1f79db`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `skinlayers3d: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `skinlayers3d: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[20.2,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `skinlayers3d: {'modId': 'minecraft', 'mandatory': True, 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `skinlayers3d: {'modId': 'neoforge', 'mandatory': True, 'versionRange': '[20.2,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## Quick Skin - NeoForge - 1.21.1-3.1.1.jar
SHA-256: `96842095ff0065208bada05e5dc96f37f663e8fc56c8975f239c93d7dfb1e13b`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `quickskin: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `quickskin: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1,1.21.2)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `quickskin: {'modId': 'architectury', 'type': 'required', 'versionRange': '[13.0.6,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## letsdo-bakery-neoforge-2.1.10.jar
SHA-256: `77dd24bcb4f9a3ee31b59065ee76cddca91f5e9a4ca8ebd2d336f1419264120b`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `bakery: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `bakery: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `bakery: {'modId': 'architectury', 'type': 'required', 'versionRange': '[13.0.8,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `bakery: {'modId': 'foundation', 'type': 'required', 'versionRange': '[1.0.6,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `bakery: {'modId': 'farm_and_charm', 'type': 'required', 'versionRange': '[1.1.27,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## letsdo-brewery-neoforge-2.1.13.jar
SHA-256: `86f19a428fd37fc4c6831dc940f401b178238c51f86a95da7809cc928c24df8b`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `brewery: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `brewery: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `brewery: {'modId': 'architectury', 'type': 'required', 'versionRange': '[13.0.8,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `brewery: {'modId': 'foundation', 'type': 'required', 'versionRange': '[1.0.6,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `brewery: {'modId': 'farm_and_charm', 'type': 'required', 'versionRange': '[1.1.27,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## letsdo-farm_and_charm-neoforge-1.1.28.jar
SHA-256: `de4ec4e6e8d02de58f377953279e3fba28e2f778f35c2d07e57e4035cd9c3f70`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `farm_and_charm: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `farm_and_charm: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `farm_and_charm: {'modId': 'architectury', 'type': 'required', 'versionRange': '[13.0.8,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `farm_and_charm: {'modId': 'foundation', 'type': 'required', 'versionRange': '[1.0.5,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## letsdo-furniture-neoforge-1.1.8.jar
SHA-256: `d0f5cc5dd7675510f5a0db7a2a3cc9666c1f9bb57ad6ce6e1a3c204142161e68`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `furniture: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `furniture: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `furniture: {'modId': 'architectury', 'type': 'required', 'versionRange': '[13.0.8,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `furniture: {'modId': 'foundation', 'type': 'required', 'versionRange': '[1.0.5,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## ImmediatelyFast-NeoForge-1.6.14+1.21.1.jar
SHA-256: `15bf9bd6d8e3ae8ad35c5a4d90680424b534d9762d698c0a466965afcab5dd78`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `immediatelyfast: {'modId': 'minecraft', 'versionRange': '[1.21,1.21.1]', 'side': 'CLIENT'}`
- `immediatelyfast: {'modId': 'neoforge', 'versionRange': '[21.0.0,)', 'side': 'CLIENT'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## modernfix-neoforge-5.27.26+mc1.21.1.jar
SHA-256: `09f6842c63d14b3f1707f1f4a6f4602052f237f7efa9be135e41d3d97acf2a13`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `modernfix: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.111-beta,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `modernfix: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21, 1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `modernfix: {'modId': 'jei', 'type': 'optional', 'versionRange': '[15.8.0.11,)', 'ordering': 'NONE', 'side': 'CLIENT'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## SnowRealMagic-1.21.1-NeoForge-12.2.3.jar
SHA-256: `7077cd92e2e6402bedaea25350d077cf77107b00917151eb65cb25ffa994ad72`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `snowrealmagic: {'modId': 'kiwi', 'type': 'required', 'versionRange': '[15.8.7, )'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## epicterrain-0.1.4.jar
SHA-256: `1811eab550c590fc8c1b421243c031cbadf5703d8c8db2752e6fb637ef4bda45`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## worldgenfeaturefix-neoforge-1.21-1.0.1.jar
SHA-256: `04fbbadb92840eba56863d79a057f9d2997f1882dd648b9ba43d5dd65fa05f9b`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `worldgenfeaturefix: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.37-beta,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `worldgenfeaturefix: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21, 1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## chefsdelight-1.0.6.jar
SHA-256: `e89ccae883669019178c4c157489dff68382e6f9001b8067f1cee06b5b8b4ba2`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `chefsdelight: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.219,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `chefsdelight: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `chefsdelight: {'modId': 'farmersdelight', 'type': 'required', 'versionRange': '[1.3.4,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## entityculling-neoforge-1.11.3-mc1.21.1.jar
SHA-256: `fa73ac70a3766568203b730a1573b4b54d88fb48dff4a33d8c4a80be9b8d17d5`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `entityculling: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `entityculling: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[20.2,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `entityculling: {'modId': 'minecraft', 'mandatory': True, 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `entityculling: {'modId': 'neoforge', 'mandatory': True, 'versionRange': '[20.2,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## jei-1.21.1-neoforge-19.64.0.453.jar
SHA-256: `255f9f8e99fb61c399466b2c9f6f26648542bf19532d7952f517bc99be5a4fa7`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `jei: {'modId': 'mezz_config', 'type': 'required', 'versionRange': '[0.6.3,1.0.0)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `jei: {'modId': 'mezz_config_gui', 'type': 'optional', 'versionRange': '[0.5.5,)', 'ordering': 'AFTER', 'side': 'CLIENT'}`
- `jei: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.238,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `jei: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21, 1.21.1)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## letsdo-vinery-neoforge-1.5.5.jar
SHA-256: `f9c8f819d7af1eaca2aa5875cf5eecef6e693ee5dd61eb57ab531c1b3d9e17c1`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `vinery: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `vinery: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1,1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `vinery: {'modId': 'architectury', 'type': 'required', 'versionRange': '[13.0.8,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `vinery: {'modId': 'foundation', 'type': 'required', 'versionRange': '[1.0.1,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## mezz_config-1.21.1-neoforge-0.6.8-standalone.jar
SHA-256: `182ad8ad757175b49d573512c8fac624ee526e8138e24b36f677b0f6466e20cb`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## xaeroworldmap-neoforge-1.21.1-1.47.0.jar
SHA-256: `6a42b6f01bd96b496e5fcc07d4541bad1a699d9ec8ad58ad40d5dcfe23a7d4c7`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `xaeroworldmap: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.110-beta, 21.2.0)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `xaeroworldmap: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21, 1.21.2)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `xaeroworldmap: {'modId': 'openpartiesandclaims', 'type': 'optional', 'versionRange': '[0.32.4,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `xaeroworldmap: {'modId': 'xaerominimap', 'type': 'optional', 'versionRange': '[26.4.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `xaeroworldmap: {'modId': 'xaerobetterpvp', 'type': 'optional', 'versionRange': '[26.4.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `xaeroworldmap: {'modId': 'xaerolib', 'type': 'required', 'versionRange': '[1.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## AsyncParticles-21.1.4.7+1.21.1.jar
SHA-256: `6e1630b47fafc5eaa72c31cec042474a7841889299d0c9f52bbdd378824bdf7d`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `asyncparticles: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1,)', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `asyncparticles: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,1.21.1]', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `asyncparticles: {'modId': 'create', 'type': 'incompatible', 'versionRange': '(,6.0.9]', 'ordering': 'NONE', 'side': 'CLIENT'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## tacz-neoforge-1.21.1-1.1.8-hotfix-r7.jar
SHA-256: `fa3a09f15265a4065a566960a8deab315f6c601a5f9a542840b362d455dd5470`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `{id}: {'modId': 'neoforge', 'type': 'REQUIRED', 'versionRange': '[21,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `{id}: {'modId': 'minecraft', 'type': 'REQUIRED', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## voicechat-neoforge-1.21.1-2.6.24.jar
SHA-256: `7af3bbc34948cc0f833946fd4b0d2db7ed608f67a12702be4df6f731a4b66290`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `voicechat: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.0-beta,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `voicechat: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `voicechat: {'modId': 'cloth_config', 'type': 'optional', 'versionRange': '[15.0.127,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## yet_another_config_lib_v3-3.8.2+1.21.1-neoforge.jar
SHA-256: `b5c30321b46cfaa521645a04aff89d2804d8167a25bb23ad4b1ae8da73093a2f`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## zombieawareness-neoforge-1.21.0-1.13.2.jar
SHA-256: `8152f9fa4c0c3cdb6541ac46d852902617e80ccd121cfa43412c0b56045b40ae`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `zombieawareness: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.0-beta,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `zombieawareness: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `zombieawareness: {'modId': 'coroutil', 'mandatory': True, 'versionRange': '[1.21.0-1.3.7,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## zume-1.2.2.jar
SHA-256: `c33b99e8976dfeb0aeb1afcc2ad8e65c7310532ae5ccc38c75317d672dc95e6f`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `zume: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[20.4.195,)', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `zume: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.20.4,)', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `zume: {'modId': 'minecraft', 'type': 'required', 'mandatory': True, 'versionRange': '[1.14,1.20.5)', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `zume: {'modId': 'embeddiumplus', 'type': 'optional', 'mandatory': False, 'versionRange': '[1.2.6,)', 'ordering': 'BEFORE', 'side': 'CLIENT'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## letsdo-herbalbrews-neoforge-1.1.4.jar
SHA-256: `c84a3479d520e7a3da3f87272176ac9f3b2308ccc81cac3c51a4aac81c91406a`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `herbalbrews: {'modId': 'neoforge', 'mandatory': True, 'versionRange': '[21.1.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `herbalbrews: {'modId': 'minecraft', 'mandatory': True, 'versionRange': '[1.21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `herbalbrews: {'modId': 'architectury', 'mandatory': True, 'versionRange': '[13.0.0,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## letsdo-meadow-neoforge-1.4.9.jar
SHA-256: `ff300d3f3b19c7a7abc16ac08bbba3fb870e89c0cfb9422b3dc2e13e0bae337d`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `meadow: {'modId': 'neoforge', 'mandatory': True, 'versionRange': '[21.1.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `meadow: {'modId': 'minecraft', 'mandatory': True, 'versionRange': '[1.21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `meadow: {'modId': 'architectury', 'mandatory': True, 'versionRange': '[13.0.0,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## lexiconfig-neoforge-1.4.21-novel.jar
SHA-256: `0718d9695b5b73b7d3bc0dcf9c791499a5d5747e32f43ec3d272de4a971483ba`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `lexiconfig: {'modId': 'neoforge', 'mandatory': True, 'type': 'required', 'versionRange': '[1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `lexiconfig: {'modId': 'minecraft', 'mandatory': True, 'type': 'required', 'versionRange': '[1.21,1.21.11]', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## libIPN-neoforge-1.21.1-6.6.3.jar
SHA-256: `98f061ba69d31764fa10ab7810ca49062633e107a6b261ba3b66dc25ba5fef7b`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `libipn: {'modId': 'neoforge', 'mandatory': True, 'versionRange': '[21.1,)'}`
- `libipn: {'modId': 'minecraft', 'mandatory': True, 'versionRange': '[1.21.1, 1.21.2)'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## lithium-neoforge-0.15.4+mc1.21.1.jar
SHA-256: `488f33216030c1cb0baa33e59de3d657d08d5795a6c2080c8c8bbbc133fc8757`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `lithium: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21, 1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## mcpskins-1.1.2-neoforge-1.21.1.jar
SHA-256: `2f5c89cc27b44fa3332e5fa45fe3ef9f01c6dd79b0511f1cc7033563bf5a6177`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `mcpskins: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.233,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `mcpskins: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `mcpskins: {'modId': 'tacz', 'type': 'required', 'versionRange': '[1.1.7,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `mcpskins: {'modId': 'kubejs', 'type': 'optional', 'versionRange': '[2101.7.0,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## moredelight-26.05.20a-1.21-neoforge.jar
SHA-256: `7b261107157f8fc3273bf75707dbf4b32e3f7d4c1ca116f4bad8b45984ccd83a`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `moredelight: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.228,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `moredelight: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,1.21.1)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `moredelight: {'modId': 'farmersdelight', 'type': 'required', 'versionRange': '*', 'ordering': 'NONE', 'side': 'BOTH'}`
- `moredelight: {'modId': 'delightlib', 'type': 'required', 'versionRange': '*', 'ordering': 'NONE', 'side': 'BOTH'}`
- `moredelight: {'modId': 'expandeddelight', 'type': 'optional', 'versionRange': '*', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `moredelight: {'modId': 'casualness_delight', 'type': 'optional', 'versionRange': '*', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `moredelight: {'modId': 'corn_delight', 'type': 'optional', 'versionRange': '*', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## resourcefulconfig-neoforge-1.21-3.0.11.jar
SHA-256: `25b4f3502d25c535004acd4a9420272fff01d2f1e2df352239fec93fdab005d4`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `resourcefulconfig: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[20.5,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `resourcefulconfig: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.20.5,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## servercore-neoforge-1.5.19+1.21.1.jar
SHA-256: `a5706aa0bb3a47c5f1adab44306685736688ec03414f60beb4fcbe05b99f5a82`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `servercore: {'modId': 'minecraft', 'required': True, 'versionRange': '[1.21,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `servercore: {'modId': 'neoforge', 'required': True, 'versionRange': '[20.2.86,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## snowy-neoforge-3.0.0.jar
SHA-256: `cef1f62216e6a9e7620327439858dd9103dbbf8cf976b97b40dcc5533fa4a9c5`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `snowy: {'modId': 'neoforge', 'mandatory': True, 'versionRange': '[21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `snowy: {'modId': 'minecraft', 'mandatory': True, 'versionRange': '[1.21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## sodium-extra-neoforge-0.9.4+mc1.21.1.jar
SHA-256: `655b4a25d3d1ccc0f53d0589c676f0a86e46843ae537749048b4b0edc33a0f6f`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `sodium_extra: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `sodium_extra: {'modId': 'sodium', 'type': 'required', 'versionRange': '[0.8.13+mc1.21.1,)', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `sodium_extra: {'modId': 'greenlight', 'type': 'optional', 'versionRange': '[0.1.0,)', 'ordering': 'AFTER', 'side': 'CLIENT'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## sodium-neoforge-0.8.13+mc1.21.1.jar
SHA-256: `575d187b15328d7bddd8a9b1bee64333c22c14735f5780ec49eac0cd5503c08d`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `sodium: {'modId': 'minecraft', 'type': 'required', 'versionRange': '1.21.1', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `sodium: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.82,)', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `sodium: {'modId': 'embeddium', 'type': 'incompatible', 'reason': 'Sodium and Embeddium cannot be used together. Please remove Embeddium.', 'versionRange': '[0.0.1,)', 'ordering': 'NONE', 'side': 'CLIENT'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## soundattract-6.3.8d.jar
SHA-256: `5113583e6758a0c137175021055d4400a6bd1b30a9c3d9e59f3a9c441042d360`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `soundattract: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.228,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `soundattract: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `soundattract: {'modId': 'customnpcs', 'type': 'optional', 'versionRange': '[0,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `soundattract: {'modId': 'geckolib', 'type': 'optional', 'versionRange': '[0,)', 'ordering': 'AFTER', 'side': 'CLIENT'}`
- `soundattract: {'modId': 'hotbath', 'type': 'optional', 'versionRange': '[0,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `soundattract: {'modId': 'toughasnails', 'type': 'optional', 'versionRange': '[0,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `soundattract: {'modId': 'pointblank', 'type': 'optional', 'versionRange': '[0,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `soundattract: {'modId': 'quantified', 'type': 'optional', 'versionRange': '[0,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## sound-physics-remastered-neoforge-1.21.1-1.5.1.jar
SHA-256: `bddc71ecd4f074a101eb3785599d13c69e64025e1029aa0fd0a28fcf9bccf2ea`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `sound_physics_remastered: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.0-beta,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `sound_physics_remastered: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `sound_physics_remastered: {'modId': 'cloth_config', 'type': 'optional', 'versionRange': '[15.0.127,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `sound_physics_remastered: {'modId': 'voicechat', 'type': 'optional', 'versionRange': '[1.21-2.3.0,)', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## appleskin-neoforge-mc1.21-3.0.9.jar
SHA-256: `38b48dd6231341c9f964ce6e42c57ec866c6cc8f72bec938390a59bafb3922df`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `appleskin: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.0-beta,)', 'ordering': 'NONE', 'side': 'CLIENT'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## architectury-13.0.11-neoforge.jar
SHA-256: `9cc92f2c09533fc5482c60f993bd891c655a0e32b637037cdcb7c2b23adedeeb`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `architectury: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `architectury: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.110-beta,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## balm-neoforge-1.21.1-21.0.66.jar
SHA-256: `6be660e1f6d169553bf44f66d4f78bb9e96a1d66ce108d9608819e3ce6bfba34`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `balm: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.82-beta,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `balm: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## cloth-config-15.0.140-neoforge.jar
SHA-256: `65e722e0d98431a07c45f8bdd8d529a217cc8c175fde1740248bd5c1b4f3c0d4`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `cloth_config: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.110-beta,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## copycats-3.0.9+mc.1.21.1-neoforge.jar
SHA-256: `d1efdd8688af6603dff9425299ac4547ef56a7d5cfee757716ead7853276694e`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `copycats: {'modId': 'neoforge', 'mandatory': True, 'versionRange': '[21.1.200,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `copycats: {'modId': 'minecraft', 'mandatory': True, 'versionRange': '[1.21.1,1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `copycats: {'modId': 'create', 'mandatory': True, 'versionRange': '[6.0.8,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## coroutil-neoforge-1.21.0-1.3.8.jar
SHA-256: `9b32bcf2c793d33b93b5d4739c0dc4b64231025c7dc5fe40732b66d7cf4b2826`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `coroutil: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.0-beta,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `coroutil: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## create_cold_sweat-1.1.2.jar
SHA-256: `7b9260cef82a343e68c7fdbbfd8a955c1cf3bdf1f52b09989ca7971e3cce1224`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `create_cold_sweat: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `create_cold_sweat: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1,1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `create_cold_sweat: {'modId': 'create', 'type': 'required', 'versionRange': '[0.5.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `create_cold_sweat: {'modId': 'cold_sweat', 'type': 'required', 'versionRange': '[2,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## create-1.21.1-6.0.10.jar
SHA-256: `ef87fe5709f1ba1f5b8bb20a2925b5afb4669e178fd6d8bf10c167759eefe37a`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `create: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.219,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `create: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `create: {'modId': 'flywheel', 'type': 'required', 'versionRange': '[1.0.0,2.0)', 'ordering': 'AFTER', 'side': 'CLIENT'}`
- `create: {'modId': 'ponder', 'type': 'required', 'versionRange': '[1.0.82,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `create: {'modId': 'sodium', 'type': 'optional', 'reason': 'Versions before 0.6.9 do not include the neccesary APIs Create needs to work properly with Sodium.', 'versionRange': '[0.6.9,)', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `create: {'modId': 'lithium', 'type': 'optional', 'reason': 'Versions before 0.14.7 crash when paired with Create, Update Lithium.', 'versionRange': '[0.14.7,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `create: {'modId': 'journeymap', 'type': 'optional', 'reason': 'Versions before 1.21.1-6.0.0-beta.46 do not contain the APIs Create requires to work with JourneyMap.', 'versionRange': '[1.21.1-6.0.0-beta.46,)', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `create: {'modId': 'xaeroworldmap', 'type': 'optional', 'reason': "Versions before 1.40.2 do not contain the classes Create requires to work with Xaero's World Map.", 'versionRange': '[1.40.2,)', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `create: {'modId': 'radium', 'type': 'incompatible', 'reason': 'Radium is a unofficial port of Lithium, Lithium is now natively available for NeoForge and does not suffer from the same issues radium does, use Lithium instead.', 'ordering': 'NONE', 'side': 'BOTH'}`
- `create: {'modId': 'palladium', 'type': 'incompatible', 'reason': "Palladium does not improve memory usage by anything meaningful, and results in broken visuals for Create's blocks with connected textures.", 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## createdeco-2.1.3.jar
SHA-256: `edacf1ad0bd6b9f1667d711650dc0cde604356d91caca7ca1ec428c2f9400c6e`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `createdeco: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.209,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `createdeco: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `createdeco: {'modId': 'create', 'type': 'required', 'versionRange': '[6.0.7,6.1.0)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## curios_for_ammo_box-1.21.1-1.2.0.jar
SHA-256: `80baab113fe5c25eb5e317dc607140b25ac55f59c4512604be5ad16ad6e7837a`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `curios_for_ammo_box: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `curios_for_ammo_box: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1,1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `${mod_id}: {'modId': 'forge', 'mandatory': True, 'versionRange': '${forge_version_range}', 'ordering': 'NONE', 'side': 'BOTH'}`
- `${mod_id}: {'modId': 'minecraft', 'mandatory': True, 'versionRange': '${minecraft_version_range}', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## delightlib-26.05.18-1.21-neoforge.jar
SHA-256: `12cec5fe907a23a975898948352868d5cbcf5fd5cab7aad415750becdcc7c5c4`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `delightlib: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.228,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `delightlib: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,1.21.1)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `delightlib: {'modId': 'farmersdelight', 'type': 'required', 'versionRange': '*', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## ferritecore-7.0.3-neoforge.jar
SHA-256: `d87ea28262715ebff45b8a82d493e6b468e7a4521bc021df5d88302196d030a8`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `ferritecore: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.218,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `ferritecore: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1,1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## iris-neoforge-1.8.14-beta.1+mc1.21.1.jar
SHA-256: `60d5f8bf52f25e9986440f4a4270a6bd986d9cff994510e1108ac1547063b314`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `iris: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,1.21.1)', 'ordering': 'NONE', 'side': 'CLIENT'}`
- `iris: {'modId': 'embeddium', 'type': 'incompatible', 'reason': 'Iris and Embeddium cannot be used together. Please use Sodium 0.8 instead.', 'versionRange': '[0.0.1,)', 'ordering': 'NONE', 'side': 'CLIENT'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## kotlinforforge-5.12.0-all.jar
SHA-256: `2785a4dd6de5c6c56065fd8eb789c82771bd2ee773c30794c23160a3b2c39139`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## lambdynamiclights-4.8.11+1.21.1.jar
SHA-256: `913b0358b1031828f1e060ea0ee361232dc2a1c82464f488a0a920739ce7c763`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `lambdynlights: {'modId': 'lambdynlights_runtime', 'type': 'required', 'versionRange': '[4.8.11+1.21.1,)', 'ordering': 'NONE', 'side': 'CLIENT'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## letmedespawn-1.21.x-neoforge-1.5.0.jar
SHA-256: `074ffdbe34bf97b7d15fa4db7cfff547578a9c2f547479128a43d184c4ca642a`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `letmedespawn: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21,)', 'ordering': 'NONE', 'side': 'SERVER'}`
- `letmedespawn: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,)', 'ordering': 'NONE', 'side': 'SERVER'}`
- `letmedespawn: {'modId': 'almanac', 'type': 'required', 'versionRange': '[1.0.2,)', 'ordering': 'AFTER', 'side': 'SERVER'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## MouseTweaks-neoforge-mc1.21-2.26.1.jar
SHA-256: `68e6f4201c5de97b77929a7215c9552495696ca6a3bf3ae4eacc34e135f6cc8b`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## MTS Official Pack-1.21.1-V29.jar
SHA-256: `f82e67f6c0cf85f79c6b295ef874890e0dc4460204d7768a4a46354d87a0b5d8`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `mtsofficialpack: {'modId': 'mts', 'type': 'required', 'versionRange': '[22.6.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `mtsofficialpack: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `mtsofficialpack: {'modId': 'mts', 'mandatory': True, 'versionRange': '[22.17.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## OAmP-1.21.1-V3.jar
SHA-256: `74311b946527c6dbdc3b7cce14604bdae60add5ec7445cbe9776a78ffc433769`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `oamp: {'modId': 'mts', 'mandatory': True, 'versionRange': '[23.0.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `oamp: {'modId': 'mtsofficialpack', 'mandatory': True, 'versionRange': '[29,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `oamp: {'modId': 'mts', 'mandatory': True, 'versionRange': '[23.0.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `oamp: {'modId': 'mtsofficialpack', 'mandatory': True, 'versionRange': '[29,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## R.A.G.E 3.0_beta2_1.16.5-26.1.jar
SHA-256: `91acc61e6642d43ed523d69ea25bf95fde378b95bbd0db895ca696e71740fd21`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## ScalableLux-neoforge-0.3.0-alpha.0.8-all.jar
SHA-256: `f2bbe8646a6b813e9af10a9a381550e71412c7df2ea9dbcdfd77bc66c669a92a`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `scalablelux: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## Toadlib-1.3.2-1.21-1.21.1.jar
SHA-256: `117fb312b170b5b38f1cd24ca51630737a9846412d3d14e69c2381b7c68b22dd`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `toadlib: {'modId': 'neoforge', 'type': 'required', 'versionRange': '${neo_version_range}', 'ordering': 'NONE', 'side': 'BOTH'}`
- `toadlib: {'modId': 'minecraft', 'type': 'required', 'versionRange': '${minecraft_version_range}', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## UndeadNights-2.3.1-NeoForge-mc1.21.jar
SHA-256: `828b43b7ad2837ba6fb747911ceabc47b9a9ed853658572e693de50e442d2c33`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `undeadnights: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `undeadnights: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21, 1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## Almanac-1.21.1-2-neoforge-1.5.2.jar
SHA-256: `379893246c33aaa6dd8e4a8711e349cd6835e08c2bd5b8bd7b7e81be9822aacb`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `almanac: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21,)', 'ordering': 'NONE', 'side': 'SERVER'}`
- `almanac: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,)', 'ordering': 'NONE', 'side': 'SERVER'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## ColdSweat-2.4.3.1.jar
SHA-256: `e605022f1a9a8229e9840e1ee8570a4bd7f8cfee3c432b978bbccfe56a8c6ce9`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `cold_sweat: {'modId': 'neoforge', 'mandatory': True, 'versionRange': '[21.1.181,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `cold_sweat: {'modId': 'minecraft', 'mandatory': True, 'versionRange': '[1.21.1,1.21.2)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## CreateNumismatics-1.1.0+neoforge-mc1.21.1.jar
SHA-256: `d33a33b46f923462ae6806a024851afaefa473ced0e95bf405f8ebc13abce767`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `numismatics: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.228,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `numismatics: {'modId': 'minecraft', 'type': 'required', 'versionRange': '1.21.1', 'ordering': 'NONE', 'side': 'BOTH'}`
- `numismatics: {'modId': 'create', 'type': 'required', 'versionRange': '[6.0.10,6.1.0)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## FarmersDelight-1.21.1-1.3.4.jar
SHA-256: `139ad7696462c89c03eea463f805abffa552526c5dadaadae221dd9624cb197c`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `farmersdelight: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.219,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `farmersdelight: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `farmersdelight: {'modId': 'crafttweaker', 'type': 'optional', 'versionRange': '[14.0.6,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## Immersive Vehicles-1.21.1-24.0.0.jar
SHA-256: `1d2f7512604636265703b29fdf13d7f8ef2323694b6435f4392973da6e78d251`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `mts: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## InventoryProfilesNext-neoforge-1.21.1-2.2.5.jar
SHA-256: `05f1b8660f74f543fba61d4ce7cf8632d4c69a95b7c15b1a6fd442be2e397ca6`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `inventoryprofilesnext: {'modId': 'neoforge', 'mandatory': True, 'versionRange': '[21, 22.2)'}`
- `inventoryprofilesnext: {'modId': 'minecraft', 'mandatory': True, 'versionRange': '[1.21.1, 1.21.2)'}`
- `inventoryprofilesnext: {'modId': 'libipn', 'mandatory': True, 'versionRange': '[6.6.3, 6.7)'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## Kiwi-1.21.1-NeoForge-15.8.7.jar
SHA-256: `f1222ac3773b2814d40ee6e77129bb27a29d82ec76d7a878ba23d3f5f9f8a392`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## orva_alarms-4.2-neoforge-1.21.1.jar
SHA-256: `2fd7d492aaa12af93a454eaee1f4d45a3581b6b89ae496a2af6e43889ed90946`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `orva_alarms: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.232,)', 'ordering': 'AFTER', 'side': 'BOTH'}`
- `orva_alarms: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1]', 'ordering': 'AFTER', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## baguettelib-1.21.1-NeoForge-2.0.7.jar
SHA-256: `a1af3ae5c2945240bff3afa779621d9d8e21fb23bb6b1433f584e746735bae24`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `baguettelib: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[4,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `baguettelib: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1,1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## curios-neoforge-9.5.1+1.21.1.jar
SHA-256: `a45df2125c26219974aba7507ffc9afe7b83acc941a386af3faacb1cc0056fde`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `curios: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.1.60,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `curios: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21, 1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## gravestonecurioscompat-1.21.1-NeoForge-4.2.0.jar
SHA-256: `ad1959bca2a0b49270828e20d34a8b7545e6c2bec168ace8274cca49bc55e2b7`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `gravestonecurioscompat: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[4,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `gravestonecurioscompat: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21.1,1.22)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `gravestonecurioscompat: {'modId': 'gravestone', 'type': 'required', 'versionRange': '[1.0.24,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `gravestonecurioscompat: {'modId': 'curios', 'type': 'required', 'versionRange': '[9.0.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `gravestonecurioscompat: {'modId': 'baguettelib', 'type': 'required', 'versionRange': '[1.0.0,)', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.


## gravestone-neoforge-1.21.1-1.0.40.jar
SHA-256: `204be9ccb8632a56a87aee9aab4c7874d0f6749f566c07f5dd420d24e24dc8b0`

Зависимости (side — сторона проверки зависимости, не сторона установки владельца):
- `gravestone: {'modId': 'neoforge', 'type': 'required', 'versionRange': '[21.0.0-beta,)', 'ordering': 'NONE', 'side': 'BOTH'}`
- `gravestone: {'modId': 'minecraft', 'type': 'required', 'versionRange': '[1.21,1.21.1]', 'ordering': 'NONE', 'side': 'BOTH'}`
- `gravestone: {'modId': 'jade', 'type': 'optional', 'versionRange': '*', 'ordering': 'NONE', 'side': 'BOTH'}`

Каналы/кодеки: пути классов в lock являются только указателями для исследования.
Проверки: загрузка фиксированного профиля; dedicated server + обычный второй клиент;
регистрация контента; модели/GUI; действия и серверный результат. Общая загрузка выполнена; индивидуальные сценарии не проверены.
Поддержка серверной механики выполняется настоящим серверным Java-модом. Аддон bridge
не заменяет Create/TACZ/MTS/Cold Sweat и не объявляет их автоматически совместимыми.
