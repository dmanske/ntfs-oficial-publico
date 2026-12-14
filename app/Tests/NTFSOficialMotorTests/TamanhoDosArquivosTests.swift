import XCTest

/// Trava das 600 linhas (regra do Daniel, 28/11/2026): nenhum arquivo de código do projeto passa de 600 linhas.
/// Os que já passavam quando a trava nasceu ficam em `tetos` com o tamanho daquele dia: só podem diminuir.
/// Ao dividir um deles, baixe (ou apague) o teto aqui. Hoje nenhum passa, então a lista está vazia.
/// Fora da conta: testes, `terceiros/` (submódulos), `build/`, `.build/` e a pasta `.git`.
/// Rodar (na pasta `app/`): `swift test --filter TamanhoDosArquivosTests`
final class TamanhoDosArquivosTests: XCTestCase {
    static let limite = 600
    static let extensoes: Set<String> = ["swift", "c", "h", "m", "sh", "py"]
    static let pastasFora: Set<String> = ["terceiros", "build", ".build", ".git", "node_modules"]

    /// Caminho relativo à raiz do repositório → teto atual (linhas). Só pode diminuir.
    static let tetos: [String: Int] = [:]

    private var raiz: URL {
        // .../app/Tests/NTFSOficialMotorTests/<este arquivo> → raiz do repositório
        URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent().deletingLastPathComponent()
            .deletingLastPathComponent().deletingLastPathComponent()
    }

    private func linhas(_ url: URL) -> Int {
        guard let texto = try? String(contentsOf: url, encoding: .utf8) else { return 0 }
        var n = texto.split(separator: "\n", omittingEmptySubsequences: false).count
        if texto.hasSuffix("\n") { n -= 1 }
        return n
    }

    private func ehTeste(_ rel: String, _ nome: String) -> Bool {
        nome.hasSuffix("Tests.swift") || rel.contains("/Tests/") || nome.hasPrefix("testar-")
    }

    private func medir() throws -> [String: Int] {
        let base = raiz
        let e = try XCTUnwrap(FileManager.default.enumerator(at: base, includingPropertiesForKeys: nil))
        var medidos: [String: Int] = [:]
        for case let url as URL in e {
            if Self.pastasFora.contains(url.lastPathComponent) { e.skipDescendants(); continue }
            guard Self.extensoes.contains(url.pathExtension) else { continue }
            let rel = String(url.path.dropFirst(base.path.count + 1))
            if ehTeste(rel, url.lastPathComponent) { continue }
            medidos[rel] = linhas(url)
        }
        return medidos
    }

    func testNenhumArquivoPassaDoLimite() throws {
        let medidos = try medir()
        XCTAssertGreaterThan(medidos.count, 20, "não achou os arquivos do projeto (caminho errado?)")
        var problemas: [String] = []
        for (rel, n) in medidos.sorted(by: { $0.key < $1.key }) {
            let teto = Self.tetos[rel] ?? Self.limite
            if n > teto {
                problemas.append(Self.tetos[rel] == nil
                    ? "\(rel): \(n) linhas (limite \(Self.limite)). Divida o arquivo."
                    : "\(rel): \(n) linhas, acima do teto de \(teto). Ele só pode diminuir: divida o que cresceu.")
            }
        }
        XCTAssertTrue(problemas.isEmpty, problemas.joined(separator: "\n"))
    }

    /// Teto que sobrou de um arquivo que já foi dividido abaixo de 600 (ou apagado) deve sair da lista.
    func testTetosSemSobra() throws {
        let medidos = try medir()
        var sobras: [String] = []
        for rel in Self.tetos.keys.sorted() {
            guard let n = medidos[rel] else { sobras.append("\(rel): não existe mais"); continue }
            if n <= Self.limite { sobras.append("\(rel): já está com \(n) linhas; tire da lista de tetos") }
        }
        XCTAssertTrue(sobras.isEmpty, sobras.joined(separator: "\n"))
    }
}
