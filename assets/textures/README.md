# Текстуры комнаты

concrete-uniform.png — текущий вариант для стен, потолка и пола; asset://textures/concrete-uniform.png. По запросу пользователя бетон сделан более монотонным: убраны крупные пятна и трещины, оставлены слабые мелкие поры. Повторение одной плитки на 2×2 м, REPEAT и линейная фильтрация с mipmaps. Цвета нейтральные; холодный оттенок создаёт свет, а не рисунок.

concrete-original.png — первый сгенерированный вариант бетона с тонкой фактурой, порами и небольшими трещинами. Сохранён как исходник правки, в комнате не используется.

concrete-toon.png — второй, более упрощённый мультяшный вариант 1254×1254. Сохранён как альтернативный материал, в комнате не используется.

Варианты созданы встроенным image_gen (без CLI/API key): исходная бетонная плитка, упрощение до мультяшной и затем более однородная правка исходника. Промпт текущей правки сохранён в concrete-uniform-prompt.txt. Промпт первого варианта:

> Use case: stylized-concept. Asset type: seamless tileable diffuse albedo texture for concrete walls, floor and ceiling in a first-person 3D game. Generate one square 1024x1024 image filled edge to edge with painted concrete. Style: deliberately cartoon-like, hand-painted matte concrete, broad simplified pale neutral-grey patches, a few soft charcoal pores, tiny rounded chips and sparse subtle short hairline cracks. Low contrast, readable broad shapes, no photographic noise, no pixel art, no outlines around the image, no bricks or masonry grid. Base colour a medium-light neutral grey, no blue tint baked into the surface. Flat even illumination with absolutely no highlights, directional shadows, vignettes, perspective or baked lighting. Seamless left/right and top/bottom edges for repeated tiling. Orthographic close-up surface only, no objects, no text, no labels, no watermark, fully opaque.

Промпт редактирования для второго варианта:

> Edit this concrete texture into a clearly CARTOON hand-painted game albedo texture. Preserve its neutral pale grey concrete identity and seamless square tileability. Remove all fine realistic grain and noise. Redraw as much larger, simple soft-edged angular grey patches in ONLY three or four flat grey tones, with a few tiny dark stylized chips and very sparse short simple cracks. Make it look painted for a low-poly cartoon game, noticeably non-photographic and clean; no 3D rendering, no highlights, no directional lighting, no shadows, no vignette, no text or watermark. Edge-to-edge opaque square texture tile, flat uniform diffuse albedo. Important: broad simplified cartoon shapes, not a realistic concrete photograph.

Старая assets/doriax.png сохранена, в игровой комнате не используется.
