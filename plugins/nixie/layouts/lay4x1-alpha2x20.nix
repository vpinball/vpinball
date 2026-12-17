# Default layout for alphanumeric display with 2 x 20 digit score displays
# Based on Gottlieb System 80B and System 3 displays with a blue glass filter

- ScoreView
	Width: 49.5
	Height: 12.375
	Fit: Contain

	Visuals:
		- SegDisplay:
			Rect: [0,1.2,49.5,5]
			Src: ctrl://default/seg?id=0
			XPos: [0.00, 2.42, 4.84, 7.27, 9.69, 12.11, 14.53, 16.95, 19.38, 21.80, 24.22, 26.64, 29.06, 31.48, 33.91, 36.33, 38.75, 41.17, 43.59, 46.02]
			Glass:
				#Tint:      [0.030,0.250,0.500]
				Roughness: 0.15
				Image:     ./Glass-Dirty-1.webp
				Area:      [0,32,990,100]
				Ambient:   [0.25,0.25,0.25]

		- SegDisplay:
			Rect: [0,6.2,49.5,5]
			Src: ctrl://default/seg?id=1
			XPos: [0.00, 2.42, 4.84, 7.27, 9.69, 12.11, 14.53, 16.95, 19.38, 21.80, 24.22, 26.64, 29.06, 31.48, 33.91, 36.33, 38.75, 41.17, 43.59, 46.02]
			Glass:
				#Tint:      [0.030,0.250,0.500]
				Roughness: 0.15
				Image:     ./Glass-Dirty-1.webp
				Area:      [0,132,990,100]
				Ambient:   [0.25,0.25,0.25]
