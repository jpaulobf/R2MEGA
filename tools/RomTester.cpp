#include "Core/Board.h"
#include "Common/Hash.h"
#include "RomReport.h"
#include <zlib.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;
using namespace R2MEGA::Core;

namespace
{
    struct Options
    {
        fs::path directory = R"(E:\Entretenimento\Emuladores\Roms\SMD\USA)";
        fs::path output;
        std::string filter, strategy = "auto";
        unsigned seconds = 90, limit = 0, jobs = 3;
    };

    std::string lower(std::string s)
    {
        for (char &c : s)
            if (c >= 'A' && c <= 'Z')
                c += 'a' - 'A';
        return s;
    }

    Options parse(int argc, char **argv)
    {
        Options opt;
        for (int i = 1; i < argc; ++i)
        {
            const std::string key = argv[i];
            if (key == "--help")
            {
                std::cout << "R2MEGA-RomTester [--rom-dir pasta] [--output pasta] [--filter texto] [--limit N]\n"
                             "  [--seconds 1..600] [--jobs 1..16] [--strategy auto|start|a|b|c|observe]\n";
                std::exit(0);
            }
            if (++i == argc)
                throw std::invalid_argument("Falta valor para " + key);
            const std::string value = argv[i];
            auto number = [&](unsigned maximum)
            {
                if (value.empty() || value.size() > 7 || value.find_first_not_of("0123456789") != std::string::npos)
                    throw std::invalid_argument("Valor invalido para " + key);
                const auto n = std::stoul(value);
                if (!n || n > maximum) throw std::invalid_argument("Valor invalido para " + key);
                return unsigned(n);
            };
            if (key == "--rom-dir") opt.directory = fs::path(value);
            else if (key == "--output") opt.output = fs::path(value);
            else if (key == "--filter") opt.filter = lower(value);
            else if (key == "--seconds") opt.seconds = number(600);
            else if (key == "--limit") opt.limit = number(9999999);
            else if (key == "--jobs") opt.jobs = number(16);
            else if (key == "--strategy") opt.strategy = lower(value);
            else throw std::invalid_argument("Opcao desconhecida: " + key);
        }
        const auto &s = opt.strategy;
        if (s != "auto" && s != "start" && s != "a" && s != "b" && s != "c" && s != "observe")
            throw std::invalid_argument("Estrategia invalida");
        if (opt.output.empty()) opt.output = opt.directory / "output";
        return opt;
    }

    std::vector<fs::path> scan(const Options &opt)
    {
        std::vector<fs::path> files;
        for (auto &item : fs::directory_iterator(opt.directory))
        {
            const auto &p = item.path();
            const auto ext = lower(p.extension().string());
            if ((ext == ".zip" || ext == ".md" || ext == ".bin" || ext == ".smd" || ext == ".gen") &&
                item.is_regular_file() && lower(p.filename().u8string()).find(opt.filter) != std::string::npos)
                files.push_back(p);
        }
        std::sort(files.begin(), files.end());
        if (opt.limit && files.size() > opt.limit) files.resize(opt.limit);
        if (files.empty()) throw std::runtime_error("Nenhuma ROM encontrada.");
        return files;
    }

    // PNG RGB sem filtros, com uma linha por vez na ordem do framebuffer do VDP.
    using Bytes = std::vector<std::uint8_t>;
    void append32(Bytes &dest, std::uint32_t value)
    {
        for (int shift = 24; shift >= 0; shift -= 8)
            dest.push_back(std::uint8_t(value >> shift));
    }

    void chunk(Bytes &png, const char *type, const Bytes &data)
    {
        append32(png, std::uint32_t(data.size()));
        const auto offset = png.size();
        png.insert(png.end(), type, type + 4);
        png.insert(png.end(), data.begin(), data.end());
        append32(png, crc32(0, png.data() + offset, uInt(data.size() + 4)));
    }

    void writePng(const fs::path &path, const VDP &vdp)
    {
        const auto &pixels = vdp.pixels();
        const unsigned width = vdp.visibleWidth();
        Bytes raw, header, png{137, 80, 78, 71, 13, 10, 26, 10};
        append32(header, width);
        append32(header, VDP::height);
        header.insert(header.end(), {8, 2, 0, 0, 0});
        chunk(png, "IHDR", header);
        raw.reserve((width * 3 + 1) * VDP::height);
        for (unsigned y = 0; y < VDP::height; ++y)
        {
            raw.push_back(0);
            for (unsigned x = 0; x < width; ++x)
            {
                const auto color = pixels[y * VDP::width + x];
                raw.push_back(std::uint8_t(color >> 16));
                raw.push_back(std::uint8_t(color >> 8));
                raw.push_back(std::uint8_t(color));
            }
        }
        uLongf size = compressBound(uLong(raw.size()));
        Bytes compressed(size);
        if (compress2(compressed.data(), &size, raw.data(), uLong(raw.size()), 3) != Z_OK)
            throw std::runtime_error("Erro ao compactar PNG");
        compressed.resize(size);
        chunk(png, "IDAT", compressed);
        chunk(png, "IEND", {});
        std::ofstream file;
        file.exceptions(std::ios::badbit | std::ios::failbit);
        file.open(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(png.data()), png.size());
        file.close();
    }

    struct Result
    {
        std::string name, product, error;
        std::vector<std::string> warnings;
        std::vector<std::pair<unsigned, std::string>> images;
        unsigned pc = 0, seconds = 0, probes = 0, changes = 0;
        bool audio = false, response = false;
        int status() const { return !error.empty() ? 2 : !warnings.empty() ? 1 : 0; }
    };

    constexpr unsigned fps = 60;
    unsigned buttons(const std::string &strategy, unsigned frame)
    {
        using Pad = ControllerInput;
        const unsigned t = frame / fps;
        if (strategy == "observe") return 0;
        if (strategy == "auto")
        {
            // Pulsos separados por 1,5 s deixam o jogo perceber a liberação dos botões.
            if (t >= 45 && t % 10 < 3)
                return Pad::Right | (t % 10 == 1 ? Pad::A : t % 10 == 2 ? Pad::B : 0);
            if (frame < 180 || frame % 90 >= 8) return 0;
            if (t < 12) return Pad::Start;
            if (t == 18) return Pad::Left;
            if (t < 45) return frame % 360 < 90 && t >= 20 ? Pad::Start : Pad::A;
            constexpr unsigned sequence[] = {Pad::Start, Pad::A, Pad::B, Pad::C};
            return sequence[(frame / 90) % 4];
        }
        if (t < 5) return 0;
        if (frame % fps >= 8) return 0;
        if (t == 5 || t == 10) return Pad::Start;
        if (t < 12 || (t % 3 && t != 20)) return 0;
        if (strategy == "start" || t % 12 == 0) return Pad::Start;
        if (strategy == "a") return Pad::A;
        if (strategy == "b") return Pad::B;
        return Pad::C;
    }

    void runFrame(Board &board, unsigned pad)
    {
        board.setControllerButtons(0, std::uint16_t(pad));
        unsigned cycles = VDP::masterCyclesPerLine * VDP::linesPerFrame;
        while (cycles) board.advanceToM68KEdge(cycles);
    }

    std::string hexPc(unsigned pc)
    {
        std::ostringstream s;
        s << '$' << std::hex << std::uppercase << std::setw(6) << std::setfill('0') << (pc & 0xffffff);
        return s.str();
    }

    void testRom(const Options &opt, const fs::path &path, const std::string &prefix, Result &r)
    {
        auto board = std::make_unique<Board>();
        board->insertCartridge(Cartridge::load(path));
        if (auto h = board->cartridge().header()) r.product = h->productCode;
        const auto &cpu = board->m68k();
        const auto &vdp = board->vdp();
        std::uint64_t lastHash = 0;
        unsigned black = 0, still = 0, loop = 0, idle = 0;
        std::vector<float> audio;
        for (unsigned t = 0; t < opt.seconds; ++t)
        {
            // O ramo sem comandos só existe durante um segundo. Nunca altera a execução principal.
            std::unique_ptr<Board> neutral;
            if (!r.response && (t == 6 || t == 10 || t == 12 || t == 18 || t == 24 ||
                                t == 30 || t == 45 || t == 60) && buttons(opt.strategy, t * fps))
            {
                neutral = board->restoredState(board->saveState());
                ++r.probes;
            }
            unsigned minPc = 0xffffff, maxPc = 0;
            const auto before = cpu.state().instructions;
            for (unsigned f = 0; f < fps; ++f)
            {
                runFrame(*board, buttons(opt.strategy, t * fps + f));
                r.pc = cpu.state().pc & 0xffffff;
                minPc = std::min(minPc, r.pc);
                maxPc = std::max(maxPc, r.pc);
                board->takeAudio(audio);
                if (!r.audio)
                    r.audio = std::any_of(audio.begin(), audio.end(), [](float v) { return std::abs(v) > 0.001f; });
                if (neutral)
                {
                    runFrame(*neutral, 0);
                    neutral->takeAudio(audio);
                }
            }
            if (neutral && vdp.pixels() != neutral->vdp().pixels()) r.response = true;
            const auto &pixels = vdp.pixels();
            const auto hash = R2MEGA::Common::fnv1a64(reinterpret_cast<const std::uint8_t *>(pixels.data()),
                                                       pixels.size() * sizeof(pixels[0]));
            const bool dark = std::all_of(pixels.begin(), pixels.end(), [](auto p) { return !(p & 0xffffff); });
            if (t && hash != lastHash) ++r.changes;
            still = t && hash == lastHash ? still + 1 : 0;
            black = dark ? black + 1 : 0;
            idle = before == cpu.state().instructions ? idle + 1 : 0;
            loop = maxPc - minPc <= 16 ? loop + 1 : 0;
            lastHash = hash;
            const unsigned s = r.seconds = t + 1;
            if (s == 3 || s == 10 || s == 20 || s == 30 || s == 45 || s == 60 || s == 90 ||
                s == opt.seconds || cpu.halted())
            {
                auto image = "images/" + prefix + "-" + std::to_string(s) + ".png";
                writePng(opt.output / image, vdp);
                r.images.emplace_back(s, image);
            }
            if (cpu.halted())
            {
                r.error = "68000 em HALT";
                break;
            }
        }
        const auto &e = cpu.lastException();
        if (e.serial)
            r.warnings.push_back("Exceções do 68000: " + std::to_string(e.serial) + " (último vetor " +
                                 std::to_string(e.vector) + " em " + hexPc(e.pc) + ")");
        if (black >= 5) r.warnings.push_back("Tela preta por " + std::to_string(black) + " s");
        else if (still >= 12) r.warnings.push_back("Imagem estática por " + std::to_string(still) + " s");
        if (idle >= 3) r.warnings.push_back("CPU sem executar instruções");
        else if (loop >= 5 && still >= 5) r.warnings.push_back("Possível loop do 68000");
        if (!r.audio && r.seconds >= 10) r.warnings.push_back("Sem áudio detectado");
        if (r.probes >= 2 && !r.response) r.warnings.push_back("Sem resposta visual nas sondagens");
    }

    std::string escape(const std::string &text)
    {
        std::string out;
        for (char c : text)
        {
            if (c == '&') out += "&amp;";
            else if (c == '<') out += "&lt;";
            else if (c == '>') out += "&gt;";
            else out += c;
        }
        return out;
    }

    const char *labels[] = {"Sem alertas", "Revisar", "Falhas"};

    void report(const fs::path &path, const Options &opt, const std::vector<Result> &results, size_t done)
    {
        unsigned counts[3]{};
        for (const auto &r : results)
            if (!r.name.empty()) ++counts[r.status()];
        auto tmp = path;
        tmp += ".tmp";
        std::ofstream out;
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out.open(tmp, std::ios::binary);
        out << reportStart << "<small>" << done << " / " << results.size() << " arquivos · "
            << opt.seconds << " s · Controle: " << opt.strategy << "</small></header>"
               "<details><summary>Como interpretar os resultados</summary>"
               "<p>As capturas usam tempo emulado (60 quadros/s). Cada sondagem compara um segundo com e sem comandos "
               "a partir do mesmo estado. Uma diferença visual não confirma que a primeira fase começou. "
               "Menus, pausas e cenas silenciosas podem gerar alertas. Clique em uma captura e use as setas para navegar.</p></details>"
               "<nav><input type=search placeholder='Pesquisar jogo…' aria-label='Pesquisar jogo'><button>Todos "
            << done << "</button>";
        for (int i = 0; i < 3; ++i)
            out << "<button>" << labels[i] << " " << counts[i] << "</button>";
        out << "<output></output></nav><main>\n";
        for (auto &r : results)
        {
            if (r.name.empty()) continue;
            out << "<article data-s=\"" << r.status() << "\"><h2><strong>" << escape(r.name)
                << "</strong><small>" << escape(r.product) << "</small><span>" << labels[r.status()] << "</span></h2>";
            if (!r.error.empty() || !r.warnings.empty())
            {
                out << "<ul>";
                if (!r.error.empty()) out << "<li>" << escape(r.error) << "</li>";
                for (auto &w : r.warnings) out << "<li>" << escape(w) << "</li>";
                out << "</ul>";
            }
            if (r.seconds)
            {
                out << "<div class=shots>";
                for (auto &[s, image] : r.images)
                    out << "<a href=\"" << image << "\"><img loading=lazy alt='Captura' src=\"" << image << "\">"
                        << s << " s</a>";
                out << "</div><footer>PC " << hexPc(r.pc) << " · Áudio " << (r.audio ? "detectado" : "não detectado")
                    << " · Mudanças entre amostras: " << r.changes << " · Controle: "
                    << (!r.probes ? "não avaliado" : r.response ? "efeito visual detectado" : "sem efeito visual observado")
                    << "</footer>";
            }
            out << "</article>\n";
        }
        out << reportEnd;
        out.close();
        fs::rename(tmp, path);
    }
}

int main(int argc, char **argv)
try
{
    const auto opt = parse(argc, argv);
    const auto files = scan(opt);
    fs::create_directories(opt.output / "images");
    const auto now = std::time(nullptr);
    std::ostringstream stamp;
    stamp << "R2MEGA-" << std::put_time(std::localtime(&now), "%Y%m%d-%H%M%S");
    auto id = stamp.str();
    for (unsigned n = 1; fs::exists(opt.output / (id + ".html")); ++n)
        id = stamp.str() + "-" + std::to_string(n);
    const auto path = opt.output / (id + ".html");
    std::vector<Result> results(files.size());
    report(path, opt, results, 0);
    std::cout << "HTML: " << path << std::endl;
    std::atomic<size_t> next{0};
    std::mutex lock;
    size_t done = 0;
    std::exception_ptr failure;
    auto work = [&]
    {
        try
        {
            for (;;)
            {
                const auto i = next.fetch_add(1);
                if (i >= files.size()) break;
                Result r;
                r.name = files[i].filename().u8string();
                try
                {
                    testRom(opt, files[i], id + "-" + std::to_string(i + 1), r);
                }
                catch (const std::exception &e)
                {
                    r.error = e.what();
                }
                std::lock_guard<std::mutex> guard(lock);
                results[i] = std::move(r);
                std::cout << "[" << ++done << "/" << files.size() << "] " << labels[results[i].status()]
                          << " - " << results[i].name << std::endl;
                report(path, opt, results, done);
            }
        }
        catch (...)
        {
            std::lock_guard<std::mutex> guard(lock);
            failure = std::current_exception();
            next = files.size();
        }
    };
    std::vector<std::thread> pool;
    try
    {
        for (unsigned i = 1; i < std::min<size_t>(opt.jobs, files.size()); ++i)
            pool.emplace_back(work);
    }
    catch (const std::system_error &)
    {
        std::cerr << "Usando menos processos simultaneos.\n";
    }
    work();
    for (auto &thread : pool) thread.join();
    if (failure) std::rethrow_exception(failure);
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << "RomTester: " << e.what() << '\n';
    return 1;
}
