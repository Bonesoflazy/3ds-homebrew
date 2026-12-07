# Makes the game's own sounds (all synthesized, nothing sampled), 22050 Hz, in romfs/audio/:
#   ambient/  night_garden, hallway_hum, pier_water, hollow_wind, dream_drone   (seamless loops, mono Ogg Vorbis)
#   music/    music_box                                                       (a seamless 24 s loop, mono Ogg Vorbis)
#   steps/    grass1-3, stone1-3, wood1-3, water1-3, soft1-3                  (footsteps, mono Ogg Vorbis)
#   heart/    beep, hum_flower, hum_eye                                       (the heart monitor, mono Ogg Vorbis)
# They are made as WAVs in a temp folder, then ffmpeg (libvorbis) packs them into .ogg (about a tenth the size).
# Needs ffmpeg on the PATH (winget install Gyan.FFmpeg). Run from apps\ijusthitmyhead:
#   powershell -ExecutionPolicy Bypass -File tools\make_sounds.ps1
# It overwrites only these files. Same seeds = the same sounds every time.
param([string]$Out = "romfs\audio")

$code = @'
using System;
using System.IO;
using System.Collections.Generic;

public static class Snd {
	public const int R = 22050;
	static Random rng = new Random(1);
	static double N() { return rng.NextDouble() * 2 - 1; }
	static double U(double a, double b) { return a + (b - a) * rng.NextDouble(); }
	const double TAU = 2 * Math.PI;

	class LP { double a, y; public LP(double fc) { Set(fc); } public void Set(double fc) { a = 1 - Math.Exp(-TAU * fc / R); } public double Run(double x) { y += a * (x - y); return y; } }
	class HP { LP lp; public HP(double fc) { lp = new LP(fc); } public double Run(double x) { return x - lp.Run(x); } }
	class BP {
		double b0, b2, a1, a2, x1, x2, y1, y2;
		public BP(double f, double q) { Set(f, q); }
		public void Set(double f, double q) {
			double w = TAU * f / R, al = Math.Sin(w) / (2 * q), a0 = 1 + al;
			b0 = al / a0; b2 = -al / a0; a1 = -2 * Math.Cos(w) / a0; a2 = (1 - al) / a0;
		}
		public double Run(double x) { double y = b0 * x + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; }
	}

	static void Wav(string path, float[] d, int ch) {
		using (FileStream fs = new FileStream(path, FileMode.Create))
		using (BinaryWriter w = new BinaryWriter(fs)) {
			int n = d.Length;
			w.Write(new byte[] { 82, 73, 70, 70 }); w.Write(36 + n * 2); w.Write(new byte[] { 87, 65, 86, 69 });
			w.Write(new byte[] { 102, 109, 116, 32 }); w.Write(16); w.Write((short)1); w.Write((short)ch); w.Write(R);
			w.Write(R * ch * 2); w.Write((short)(ch * 2)); w.Write((short)16);
			w.Write(new byte[] { 100, 97, 116, 97 }); w.Write(n * 2);
			foreach (float f in d) w.Write((short)Math.Round(Math.Max(-1.0, Math.Min(1.0, f)) * 32767));
		}
	}
	static void Normalize(float[] d, double peak) {
		double m = 1e-9; foreach (float f in d) m = Math.Max(m, Math.Abs(f));
		for (int i = 0; i < d.Length; i++) d[i] = (float)(d[i] * peak / m);
	}
	// buf holds L + X frames; the last X are crossfaded over the first X, so the result (L frames) loops without a seam.
	static float[] Loop(float[] buf, int ch, int L, int X) {
		float[] o = new float[L * ch];
		for (int f = 0; f < L; f++)
			for (int c = 0; c < ch; c++) {
				double v = buf[f * ch + c];
				if (f < X) { double w = (double)f / X; v = v * Math.Sin(w * Math.PI / 2) + buf[(L + f) * ch + c] * Math.Cos(w * Math.PI / 2); }
				o[f * ch + c] = (float)v;
			}
		return o;
	}
	// Music: what rings past the end is added onto the start.
	static float[] Fold(float[] buf, int L) {
		float[] o = new float[L];
		for (int i = 0; i < buf.Length; i++) o[i % L] += buf[i];
		return o;
	}
	static double Q(double f, double L) { return Math.Round(f * L) / L; }   // whole cycles per loop: no seam

	// ---- ambient loops ----------------------------------------------------------------------------------------

	static float[] NightGarden(int sec) {
		int L = sec * R, X = 2 * R, n = L + X;
		float[] b = new float[n * 2];
		for (int c = 0; c < 2; c++) {                       // a soft breeze, each side its own
			LP lp = new LP(260); double ph = U(0, TAU);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R, g = 0.55 + 0.45 * Math.Sin(TAU * t / (sec / 2.0) + ph);
				b[i * 2 + c] += (float)(lp.Run(N()) * 0.9 * g);
			}
		}
		for (int k = 0; k < 5; k++) {                       // crickets
			double f0 = U(3900, 5200), pan = U(0.1, 0.9), amp = U(0.05, 0.13), period = U(0.7, 1.4), t0 = U(0, 1);
			int pulses = rng.Next(3, 5);
			for (double g = t0; g < (double)n / R - 0.3; g += period * U(0.85, 1.15)) {
				if (rng.NextDouble() < 0.18) continue;          // a pause now and then
				for (int p = 0; p < pulses; p++) {
					int s0 = (int)((g + p * 0.05) * R), len = (int)(0.02 * R);
					for (int j = 0; j < len && s0 + j < n; j++) {
						double e = Math.Sin(Math.PI * j / len), v = Math.Sin(TAU * f0 * (s0 + j) / R) * e * e * amp;
						b[(s0 + j) * 2] += (float)(v * (1 - pan)); b[(s0 + j) * 2 + 1] += (float)(v * pan);
					}
				}
			}
		}
		float[] o = Loop(b, 2, L, X); Normalize(o, 0.5); return o;
	}

	static float[] HallwayHum(int sec) {
		int L = sec * R, X = R, n = L + X;
		float[] b = new float[n];
		LP room = new LP(400), buzzLp = new LP(1800);
		double[] flick = new double[n];                    // the lights' stutter: bursts of a faster buzz
		for (double t = U(0.5, 2); t < (double)n / R; t += U(1.5, 4.5)) {
			double len = U(0.08, 0.35), rate = U(14, 26);
			for (int i = (int)(t * R); i < (int)((t + len) * R) && i < n; i++)
				flick[i] = Math.Sin(TAU * rate * (i / (double)R - t)) > 0 ? 1 : 0.15;
		}
		for (int i = 0; i < n; i++) {
			double t = (double)i / R;
			double hum = 0.22 * Math.Sin(TAU * 60 * t) + 0.16 * Math.Sin(TAU * 120 * t) + 0.09 * Math.Sin(TAU * 180 * t) +
			             0.06 * Math.Sin(TAU * 240 * t) + 0.03 * Math.Sin(TAU * 360 * t);
			double buzz = buzzLp.Run(Math.Sin(TAU * 120 * t) > 0 ? 1 : -1) * (0.05 + 0.25 * flick[i]);
			b[i] = (float)(hum * (1 + 0.04 * Math.Sin(TAU * t / 4)) + buzz + room.Run(N()) * 0.35);
		}
		float[] o = Loop(b, 1, L, X); Normalize(o, 0.45); return o;
	}

	static float[] PierWater(int sec) {
		int L = sec * R, X = 2 * R, n = L + X;
		float[] b = new float[n * 2];
		for (int c = 0; c < 2; c++) {
			LP lp = new LP(500), deep = new LP(70); double ph = c * 1.3;
			for (int i = 0; i < n; i++) {
				double t = (double)i / R, s = Math.Sin(TAU * t / 5.0 + ph);
				double swell = 0.25 + 0.75 * Math.Pow(Math.Max(0, s), 3) + 0.2 * Math.Max(0, Math.Sin(TAU * t / (sec / 2.0) + ph));
				lp.Set(350 + 900 * swell);
				b[i * 2 + c] += (float)(lp.Run(N()) * swell * 0.9 + deep.Run(N()) * 1.6);
			}
		}
		for (double t = 0.3; t < (double)n / R - 0.4; t += U(0.5, 1.8)) {   // water lapping against the posts
			BP bp = new BP(U(500, 1300), 1.8); double pan = U(0.15, 0.85), amp = U(0.25, 0.6);
			int s0 = (int)(t * R);
			for (int j = 0; j < (int)(0.3 * R) && s0 + j < n; j++) {
				double tt = (double)j / R, e = Math.Min(1, tt / 0.008) * Math.Exp(-tt / 0.07);
				double v = bp.Run(N()) * e * amp;
				b[(s0 + j) * 2] += (float)(v * (1 - pan)); b[(s0 + j) * 2 + 1] += (float)(v * pan);
			}
		}
		float[] o = Loop(b, 2, L, X); Normalize(o, 0.5); return o;
	}

	static float[] HollowWind(int sec) {
		int L = sec * R, X = 2 * R, n = L + X;
		float[] b = new float[n * 2];
		for (int c = 0; c < 2; c++) {
			BP body = new BP(500, 3), whistle = new BP(1000, 14); double p1 = U(0, TAU), p2 = U(0, TAU);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R;
				double f = 420 + 220 * Math.Sin(TAU * t / (sec / 2.0) + p1) + 110 * Math.Sin(TAU * t / (sec / 5.0) + p2);
				double gust = 0.55 + 0.45 * Math.Sin(TAU * t / (sec / 3.0) + p1 * 2);
				body.Set(f, 3); whistle.Set(f * 2.02, 14);
				double x = N();
				b[i * 2 + c] = (float)((body.Run(x) + whistle.Run(x) * 0.6 * gust * gust) * gust);
			}
		}
		float[] o = Loop(b, 2, L, X); Normalize(o, 0.5); return o;
	}

	static float[] DreamDrone(int sec) {
		int L = sec * R, X = R, n = L + X;
		float[] b = new float[n * 2];
		double[] fs = { 73.42, 110.0, 174.61, 261.63, 220.0 };      // D, A, F, C, A: a hanging, unresolved chord
		double[] am = { 0.30, 0.22, 0.16, 0.08, 0.10 };
		for (int c = 0; c < 2; c++)
			for (int k = 0; k < fs.Length; k++) {
				double f1 = Q(fs[k], sec), f2 = Q(fs[k] * (c == 0 ? 1.004 : 0.996) + 0.1, sec), ph = U(0, TAU);
				for (int i = 0; i < n; i++) {
					double t = (double)i / R, trem = 0.75 + 0.25 * Math.Sin(TAU * t * (k + 1) / sec + ph);
					b[i * 2 + c] += (float)(am[k] * trem * (Math.Sin(TAU * f1 * t + ph) + 0.7 * Math.Sin(TAU * f2 * t)));
				}
			}
		double sh = Q(1318.5, sec);                                // a faint high shimmer that comes and goes
		for (int i = 0; i < n; i++) {
			double t = (double)i / R, e = Math.Pow(Math.Sin(Math.PI * t / (sec / 2.0)), 4) * 0.05;
			b[i * 2] += (float)(e * Math.Sin(TAU * sh * t)); b[i * 2 + 1] += (float)(e * Math.Sin(TAU * sh * t + 1.7));
		}
		float[] o = Loop(b, 2, L, X); Normalize(o, 0.45); return o;
	}

	// ---- music ------------------------------------------------------------------------------------------------

	static double Midi(int m) { return 440 * Math.Pow(2, (m - 69) / 12.0); }
	static void Tine(float[] b, double t0, int note, double amp) {
		double f = Midi(note);
		int s0 = (int)(t0 * R), len = (int)(3.5 * R);
		for (int j = 0; j < len && s0 + j < b.Length; j++) {
			double t = (double)j / R, a = Math.Min(1, t / 0.003);
			double v = Math.Sin(TAU * f * t) * Math.Exp(-t / 1.1) + 0.35 * Math.Sin(TAU * 2 * f * t) * Math.Exp(-t / 0.5) +
			           0.12 * Math.Sin(TAU * 3 * f * t) * Math.Exp(-t / 0.25) + 0.15 * Math.Sin(TAU * 5.43 * f * t) * Math.Exp(-t / 0.05);
			b[s0 + j] += (float)(v * a * amp);
		}
	}
	// An original little tune in A minor, 80 beats a minute, 8 bars (24 s): a music box with an echo.
	static float[] MusicBox() {
		double beat = 0.75; int L = 24 * R, n = L + 5 * R;
		float[] b = new float[n];
		int[] mel = { 76,2, 72,1, 69,1, 71,2, 72,2,   74,3, 72,1, 71,4,   72,2, 69,1, 64,1, 65,2, 69,2,   67,3, 65,1, 64,4,
		              76,2, 77,1, 76,1, 74,2, 72,2,   71,2, 72,1, 74,1, 76,4,   69,2, 72,1, 71,1, 69,2, 68,2,   69,6, 0,2 };
		double t = 0;
		for (int i = 0; i < mel.Length; i += 2) { if (mel[i] > 0) Tine(b, t, mel[i], 0.5); t += mel[i + 1] * beat / 2; }
		int[][] chords = { new int[] { 45, 52, 57, 60 }, new int[] { 43, 50, 55, 59 }, new int[] { 41, 48, 53, 57 }, new int[] { 40, 47, 52, 56 },
		                   new int[] { 45, 52, 57, 60 }, new int[] { 43, 50, 55, 59 }, new int[] { 50, 57, 62, 65 }, new int[] { 45, 52, 57, 64 } };
		int[] order = { 0, 1, 2, 3, 2, 1, 2, 3 };                // a rocking arpeggio, eighth notes
		for (int bar = 0; bar < 8; bar++)
			for (int e = 0; e < 8; e++) {
				int[] ch = chords[bar];
				if (bar == 6 && e >= 4) ch = new int[] { 40, 47, 52, 56 };   // Dm, then E, back to A
				Tine(b, bar * 4 * beat + e * beat / 2, ch[order[e]], 0.2);
			}
		int D = (int)(beat * 1.5 * R);                           // echo, a dotted beat later
		for (int i = D; i < n; i++) b[i] += b[i - D] * 0.3f;
		float[] o = Fold(b, L); Normalize(o, 0.6); return o;
	}

	// ---- footsteps --------------------------------------------------------------------------------------------

	static float[] Step(string kind, int v) {
		rng = new Random(100 + v * 7 + kind.Length * 31);
		double sc = 1 + (v - 1) * 0.06;                         // each variant a little different
		int n = (int)(0.35 * R);
		float[] b = new float[n];
		if (kind == "grass") {
			HP hp = new HP(1600); LP lp = new LP(7000);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R;
				double e = Math.Min(1, t / 0.004) * Math.Exp(-t / (0.045 * sc)) + 0.5 * (t > 0.06 ? Math.Exp(-(t - 0.06) / 0.04) : 0);
				double x = N() + (rng.NextDouble() < 0.03 ? N() * 3 : 0);
				b[i] = (float)(lp.Run(hp.Run(x)) * e);
			}
		} else if (kind == "stone") {
			BP scrape = new BP(3000 * sc, 1.5);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R;
				double v2 = N() * Math.Exp(-t / 0.002) + 0.6 * Math.Sin(TAU * 115 * sc * t) * Math.Exp(-t / 0.03) +
				            0.4 * scrape.Run(N()) * Math.Exp(-t / 0.04);
				if (t > 0.05) v2 += 0.4 * N() * Math.Exp(-(t - 0.05) / 0.002) + 0.25 * Math.Sin(TAU * 150 * t) * Math.Exp(-(t - 0.05) / 0.02);
				b[i] = (float)v2;
			}
		} else if (kind == "wood") {
			// A dull, hollow plank knock (the user: the old one, three clean ringing tones, "sounds more like hitting
			// bamboo"; think Minecraft's wood steps). A short noise burst, heel then toe, drives a few low, inharmonic,
			// heavily damped body modes (band-pass filters, so no clean pitch rings on), plus a low thump and a soft scuff,
			// all muffled.
			double[] mf = { 140, 225, 330, 470, 640, 880 }, mg = { 0.8, 1.0, 0.9, 0.7, 0.45, 0.25 }, mq = { 3.5, 4, 4.5, 5, 5, 5 };
			BP[] modes = new BP[mf.Length];
			for (int m = 0; m < mf.Length; m++) modes[m] = new BP(mf[m] * sc * U(0.95, 1.05), mq[m]);
			LP muffle = new LP(2600), scuffLp = new LP(1800);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R, x = 0;
				if (t < 0.012) x += N() * Math.Exp(-t / 0.004);                        // heel
				if (t >= 0.05 && t < 0.062) x += 0.45 * N() * Math.Exp(-(t - 0.05) / 0.004);   // toe
				double body = 0;
				for (int m = 0; m < mf.Length; m++) body += mg[m] * modes[m].Run(x);
				double thump = 0.12 * Math.Sin(TAU * 85 * sc * t) * Math.Exp(-t / 0.018);
				double scuff = 0.05 * scuffLp.Run(N()) * Math.Exp(-t / 0.05);
				b[i] = (float)muffle.Run(body * 10 + thump + scuff);
			}
		} else if (kind == "water") {
			BP bp = new BP(900 * sc, 0.8); LP lo = new LP(400);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R, e = Math.Min(1, t / 0.01);
				b[i] = (float)(bp.Run(N()) * e * Math.Exp(-t / 0.09) + 0.8 * lo.Run(N()) * e * Math.Exp(-t / 0.15));
			}
			for (int k = 0; k < 3; k++) {                       // little bloops
				int s0 = (int)(U(0.03, 0.2) * R), len = (int)(0.04 * R); double f0 = U(450, 700);
				for (int j = 0; j < len && s0 + j < n; j++) {
					double tt = (double)j / R, f = f0 * (1 + tt / 0.04);
					b[s0 + j] += (float)(0.15 * Math.Sin(TAU * f * tt) * Math.Sin(Math.PI * j / len));
				}
			}
		} else {   // soft: a dull thud (carpet, earth, plaster floors)
			LP lp = new LP(450 * sc);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R;
				b[i] = (float)(lp.Run(N()) * 3 * Math.Min(1, t / 0.003) * Math.Exp(-t / 0.03) + 0.5 * Math.Sin(TAU * 80 * t) * Math.Exp(-t / 0.04));
			}
		}
		int fade = (int)(0.01 * R);                              // no click at the end
		for (int i = 0; i < fade; i++) b[n - 1 - i] *= (float)i / fade;
		Normalize(b, 0.8);
		return b;
	}

	// tmp gets the loops as WAVs (ambient/, music/) for ffmpeg; dir/steps gets the footsteps.
	// ---- the heart monitor --------------------------------------------------------------------------------------

	// A small, soft monitor beep for each beat's peak.
	static float[] Beep() {
		int n = (int)(0.09 * R);
		float[] b = new float[n];
		for (int i = 0; i < n; i++) {
			double t = (double)i / R, e = Math.Min(1, t / 0.005) * Math.Min(1, (0.09 - t) / 0.03);
			b[i] = (float)(e * (Math.Sin(TAU * 1000 * t) + 0.15 * Math.Sin(TAU * 2000 * t)));
		}
		Normalize(b, 0.6); return b;
	}
	// A quiet hummed chord while the trace draws a shape (about 1 s): the flower light (a high C major chord), the eye
	// deeper (a low A with a minor third and a slow beating throb). Hummed = a few harmonics falling off, gentle vibrato.
	static float[] Hum(bool eye) {
		int n = (int)(1.2 * R);
		float[] b = new float[n];
		double[] fs = eye ? new double[] { 110, 110.7, 130.81, 164.81 } : new double[] { 523.25, 659.25, 783.99, 1046.5 };
		double[] am = eye ? new double[] { 1, 0.7, 0.45, 0.4 } : new double[] { 1, 0.75, 0.6, 0.25 };
		double fall = eye ? 1.4 : 2.2;                       // the deep one keeps more harmonics: a buzzier, darker hum
		for (int k = 0; k < fs.Length; k++) {
			double ph = U(0, TAU), vib = U(4.5, 5.5);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R, f = fs[k] * (1 + 0.003 * Math.Sin(TAU * vib * t)), v = 0;
				for (int h = 1; h <= 5; h++) v += Math.Sin(TAU * f * h * t + ph * h) / Math.Pow(h, fall);
				b[i] += (float)(am[k] * v);
			}
		}
		for (int i = 0; i < n; i++) {                        // swell in, fade out
			double t = (double)i / R, e = Math.Pow(Math.Sin(Math.PI * Math.Min(1, t / 0.35) / 2), 2) * Math.Min(1, (1.2 - t) / 0.45);
			b[i] = (float)(b[i] * e);
		}
		Normalize(b, 0.6); return b;
	}

	public static void MakeAll(string dir, string tmp) {
		string amb = Path.Combine(tmp, "ambient"), mus = Path.Combine(tmp, "music"), st = Path.Combine(tmp, "steps"), hr = Path.Combine(tmp, "heart");
		Directory.CreateDirectory(amb); Directory.CreateDirectory(mus); Directory.CreateDirectory(st); Directory.CreateDirectory(hr);
		Wav(Path.Combine(hr, "beep.wav"), Beep(), 1);
		rng = new Random(17); Wav(Path.Combine(hr, "hum_flower.wav"), Hum(false), 1);
		rng = new Random(18); Wav(Path.Combine(hr, "hum_eye.wav"), Hum(true), 1);
		rng = new Random(11); Wav(Path.Combine(amb, "night_garden.wav"), NightGarden(16), 2);
		rng = new Random(12); Wav(Path.Combine(amb, "hallway_hum.wav"), HallwayHum(12), 1);
		rng = new Random(13); Wav(Path.Combine(amb, "pier_water.wav"), PierWater(15), 2);
		rng = new Random(14); Wav(Path.Combine(amb, "hollow_wind.wav"), HollowWind(15), 2);
		rng = new Random(15); Wav(Path.Combine(amb, "dream_drone.wav"), DreamDrone(16), 2);
		rng = new Random(16); Wav(Path.Combine(mus, "music_box.wav"), MusicBox(), 1);
		foreach (string k in new string[] { "grass", "stone", "wood", "water", "soft" })
			for (int v = 1; v <= 3; v++) Wav(Path.Combine(st, k + v + ".wav"), Step(k, v), 1);
	}
}
'@

Add-Type -TypeDefinition $code -Language CSharp
$dir = (Resolve-Path -LiteralPath (Split-Path -Parent $MyInvocation.MyCommand.Path)).Path
$dir = Join-Path (Split-Path -Parent $dir) $Out
$ffmpeg = (Get-Command ffmpeg -ErrorAction SilentlyContinue)
if (-not $ffmpeg) { Write-Error "ffmpeg isn't on the PATH (winget install Gyan.FFmpeg)"; exit 1 }
$tmp = Join-Path ([IO.Path]::GetTempPath()) "ijhh_sounds"
if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
[Snd]::MakeAll($dir, $tmp)
# Mono, Vorbis quality 2 for the loops and 3 for the music (on the 3DS's speakers and earbuds that's plenty).
foreach ($folder in @("ambient", "music", "steps", "heart")) {
	New-Item -ItemType Directory -Force (Join-Path $dir $folder) | Out-Null
	$q = @{ "ambient" = "2"; "music" = "3"; "steps" = "4"; "heart" = "4" }[$folder]   # short sounds: a little better
	Get-ChildItem (Join-Path $tmp $folder) -Filter *.wav | ForEach-Object {
		$out = Join-Path (Join-Path $dir $folder) ($_.BaseName + ".ogg")
		& $ffmpeg.Source -hide_banner -loglevel error -y -i $_.FullName -ac 1 -c:a libvorbis -q:a $q $out
		$old = Join-Path (Join-Path $dir $folder) ($_.BaseName + ".wav")
		if (Test-Path $old) { Remove-Item $old }   # the .ogg replaces an older WAV of the same name
	}
}
Remove-Item -Recurse -Force $tmp
Get-ChildItem -Recurse -Include *.wav,*.ogg $dir | ForEach-Object { "{0,-40} {1,9:N0} bytes" -f $_.FullName.Substring($dir.Length + 1), $_.Length }
