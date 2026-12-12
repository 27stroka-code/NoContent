# Forge 1.20.1 adapter

Pinned target: Minecraft **1.20.1**, Forge **47.4.28**, game **Java 17**.
The original `../minecraft` NeoForge 1.21.1 / Java 21 adapter remains separate.

Use a Java 21 JDK to run Gradle 9.2.1; provide a Java 17 JDK through `JAVA17_HOME`.
The latter compiles and runs Minecraft. No machine-specific JDK path is stored here.

```powershell
./gradlew.bat :client:build :companion:build :packcompat:build :companion:runGameTestServer --console=plain
```

Ship the reobfuscated JARs from each module's `build/libs`, **not** `build/devlibs`.
ModDevGradle LegacyForge 2.0.148 supplies SRG remapping and generated Mixin refmaps.
The common library is a single selected JarJar dependency, shared by both adapters.

Modules:

- `common`: optional bounded SimpleChannel; shared collision dimensions, movement
  mathematics and frame queue. `verifySharedMovement` prevents unnoticed divergence
  from the NeoForge controller.
- `client`: full duplex IPC, real framebuffer, real mouse/key/UI input and movement
  prediction. It sends the actual loader and Minecraft versions.
- `companion`: server permissions, movement/collision authority, weapons, projectiles,
  block protection, inventory and blood healing. Forge's missing post-damage event
  is handled by checking actual health loss at the end of the server tick.
- `packcompat`: archive-specific controller ownership, duplicate HUD suppression and
  loaded-mod diagnostics. It uses Ultracraft's existing WingData component; no game
  or dependency JAR is patched.

Network abilities remain optional and negotiated. A client does not gain server
abilities merely by installing a JAR; the integrated owner or server policy must
authorize them. The archive's ordinary content dependencies remain required.

Detailed installation, tested scope, archive inventory and evidence:
[`../../docs/minecraft-bridge/forge1201.md`](../../docs/minecraft-bridge/forge1201.md).
