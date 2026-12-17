# Default layout for alphanumeric display with 4 x 7 digit score displays

- ScoreView
	Width: 280
	Height: 70
	Fit: Contain

	Visuals:
		- SegDisplay:
			Rect: [0,0,102.5,32]
			Src: ctrl://default/seg?id=0
			XPos: [0, 14.25, 28.5, 49.5, 63.75, 78]
			Glass:
				#Tint:      [0.030,0.250,0.500]
				Roughness: 0.15
				Image:     ./Glass-Dirty-1.webp
				Ambient:   [0.25,0.25,0.25]

		- SegDisplay:
			Rect: [178,0,102.5,32]
			Src: ctrl://default/seg?id=1
			XPos: [0, 14.25, 28.5, 49.5, 63.75, 78]
			Glass:
				#Tint:      [0.030,0.250,0.500]
				Roughness: 0.15
				Image:     ./Glass-Dirty-1.webp
				Ambient:   [0.25,0.25,0.25]

		- SegDisplay:
			Rect: [0,26,102.5,32]
			Src: ctrl://default/seg?id=2
			XPos: [0, 14.25, 28.5, 49.5, 63.75, 78]
			Glass:
				#Tint:      [0.030,0.250,0.500]
				Roughness: 0.15
				Image:     ./Glass-Dirty-1.webp
				Ambient:   [0.25,0.25,0.25]

		- SegDisplay:
			Rect: [178,26,102.5,32]
			Src: ctrl://default/seg?id=3
			XPos: [0, 14.25, 28.5, 49.5, 63.75, 78]
			Glass:
				#Tint:      [0.030,0.250,0.500]
				Roughness: 0.15
				Image:     ./Glass-Dirty-1.webp
				Ambient:   [0.25,0.25,0.25]

		- SegDisplay:
			Rect: [107,50,54,24]
			Src: ctrl://default/seg?id=4
			XPos: [0, 13.5]
			Glass:
				#Tint:      [0.030,0.250,0.500]
				Roughness: 0.15
				Image:     ./Glass-Dirty-1.webp
				Ambient:   [0.25,0.25,0.25]

		- SegDisplay:
			Rect: [140,50,54,24]
			Src: ctrl://default/seg?id=5
			XPos: [0, 13.5]
			Glass:
				#Tint:      [0.030,0.250,0.500]
				Roughness: 0.15
				Image:     ./Glass-Dirty-1.webp
				Ambient:   [0.25,0.25,0.25]
