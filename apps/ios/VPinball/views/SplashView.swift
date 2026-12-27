import SwiftUI

struct SplashView: View {
    private static let logo: Image = {
        let name = "vpinball-logo\(Int.random(in: 1 ... 4))"
        guard let path = Bundle.main.path(forResource: name, ofType: "webp", inDirectory: "assets"),
              let image = UIImage(contentsOfFile: path)
        else {
            return Image("vpinball-logo")
        }
        return Image(uiImage: image.preparingForDisplay() ?? image)
    }()

    let startTime = Date.now

    var body: some View {
        ZStack {
            AmbientBackgroundView()

            VStack {
                Spacer()
                TimelineView(.animation) { timeline in
                    let elapsedTime = startTime.distance(to: timeline.date)
                    Self.logo
                        .resizable()
                        .aspectRatio(contentMode: .fit)
                        .frame(maxWidth: 300)
                        .visualEffect { content, proxy in
                            content
                                .colorEffect(ShaderLibrary.shimmer(
                                    .float2(proxy.size),
                                    .float(elapsedTime),
                                    .float(0.2),
                                    .float(2.0),
                                    .float(0.4)
                                ))
                        }
                }
                .padding(50)
                Spacer()
            }
            .ignoresSafeArea()

            VStack {
                Spacer()

                VStack(spacing: 4) {
                    Text(BuildInfo.provenance)

                    Text(BuildInfo.version)
                }
                .font(.caption)
                .foregroundStyle(Color.secondary)
                .multilineTextAlignment(.center)
            }
            .padding(.bottom, 24)
        }
    }
}

#Preview {
    SplashView()
}
