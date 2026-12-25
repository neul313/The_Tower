#include "Skeleton.h"
#include "ModelLoader.h"    // FindDiffuseTextureName

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#include <algorithm>
#include <cfloat>
#include <unordered_map>

using namespace DirectX;

// ---------------------------------------------------------------------------
// Assimp 행렬 -> DirectXMath 행렬
//   Assimp는 열 벡터 방식(이동 값이 a4, b4, c4), DirectXMath는 행 벡터 방식(이동 값이 4행).
//   그래서 전치해서 옮긴다. 이걸 빼먹으면 모델이 찌그러지거나 폭발한다.
// ---------------------------------------------------------------------------
static XMFLOAT4X4 ToXM(const aiMatrix4x4& m)
{
    return XMFLOAT4X4(
        m.a1, m.b1, m.c1, m.d1,
        m.a2, m.b2, m.c2, m.d2,
        m.a3, m.b3, m.c3, m.d3,
        m.a4, m.b4, m.c4, m.d4);
}

static XMFLOAT4X4 Identity4x4()
{
    XMFLOAT4X4 m;
    XMStoreFloat4x4(&m, XMMatrixIdentity());
    return m;
}

// ===========================================================================
// Skeleton
// ===========================================================================
int Skeleton::FindNode(const std::string& part) const
{
    for (size_t i = 0; i < nodes.size(); ++i)
        if (nodes[i].name.find(part) != std::string::npos)
            return static_cast<int>(i);
    return -1;
}

void Skeleton::GetBindLocals(std::vector<XMFLOAT4X4>& out) const
{
    out.resize(nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i)
        out[i] = nodes[i].bindLocal;
}

void Skeleton::ComputePalette(const std::vector<XMFLOAT4X4>& locals, std::vector<XMFLOAT4X4>& outPalette) const
{
    // 1) 루트까지의 변환: 부모가 항상 앞 번호라서 앞에서부터 한 번만 돌면 된다.
    //    toRoot[i] = local[i] x toRoot[부모]   (행 벡터라 "내 변환 먼저, 그다음 부모")
    std::vector<XMFLOAT4X4> toRoot(nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        XMMATRIX local = XMLoadFloat4x4(&locals[i]);
        if (nodes[i].parent >= 0)
            local = local * XMLoadFloat4x4(&toRoot[nodes[i].parent]);
        XMStoreFloat4x4(&toRoot[i], local);
    }

    // 2) 뼈마다 최종 행렬 = 오프셋 x 루트까지 x 루트 보정
    const XMMATRIX fix = XMLoadFloat4x4(&rootFix);
    outPalette.resize(boneOffsets.size());
    for (size_t b = 0; b < boneOffsets.size(); ++b)
    {
        const XMMATRIX final = XMLoadFloat4x4(&boneOffsets[b]) * XMLoadFloat4x4(&toRoot[boneNodes[b]]) * fix;
        XMStoreFloat4x4(&outPalette[b], final);
    }
}

void Skeleton::PrintHierarchy() const
{
    // 노드 번호 -> 그 노드를 쓰는 뼈 번호 (출력용)
    std::vector<int> boneOfNode(nodes.size(), -1);
    for (size_t b = 0; b < boneNodes.size(); ++b)
        if (boneOfNode[boneNodes[b]] < 0) boneOfNode[boneNodes[b]] = static_cast<int>(b);

    std::vector<int> depth(nodes.size(), 0);
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        if (nodes[i].parent >= 0) depth[i] = depth[nodes[i].parent] + 1;

        std::string line(static_cast<size_t>(depth[i]) * 2, ' ');
        line += nodes[i].name.empty() ? "(no name)" : nodes[i].name;
        if (boneOfNode[i] >= 0) line += "  [bone " + std::to_string(boneOfNode[i]) + "]";
        line += "\n";
        OutputDebugStringA(line.c_str());
    }
}

// ===========================================================================
// 로딩
// ===========================================================================

// 노드 트리를 깊이 우선으로 돌며 nodes에 넣는다. 부모가 항상 자식보다 먼저 들어간다.
static void CollectNodes(const aiNode* node, int parent, Skeleton& skel,
                         std::unordered_map<std::string, int>& nameToNode,
                         std::vector<int>& meshToNode)
{
    const int index = static_cast<int>(skel.nodes.size());

    SkeletonNode n;
    n.name      = node->mName.C_Str();
    n.parent    = parent;
    n.bindLocal = ToXM(node->mTransformation);
    skel.nodes.push_back(n);
    nameToNode[n.name] = index;

    for (unsigned int i = 0; i < node->mNumMeshes; ++i)
        meshToNode[node->mMeshes[i]] = index;

    for (unsigned int i = 0; i < node->mNumChildren; ++i)
        CollectNodes(node->mChildren[i], index, skel, nameToNode, meshToNode);
}

// 정점의 빈 칸(가중치 0)에 뼈 하나를 넣는다. LimitBoneWeights 덕분에 4개를 넘지 않는다.
static void AddBoneInfluence(SkinnedVertex& v, int bone, float weight)
{
    for (int k = 0; k < 4; ++k)
    {
        if (v.boneWeights[k] == 0.0f)
        {
            v.boneIndices[k] = static_cast<uint8_t>(bone);
            v.boneWeights[k] = weight;
            return;
        }
    }
}

// 노드에 "통째로 붙는" 팔레트 항목을 하나 만든다. (뼈 없는 메시, 가중치 없는 정점용)
// 오프셋이 단위 행렬이면 최종 행렬 = 그 노드의 루트까지 변환 -> 노드를 따라 움직인다.
static int AddRigidBone(Skeleton& skel, int nodeIndex)
{
    skel.boneOffsets.push_back(Identity4x4());
    skel.boneNodes.push_back(nodeIndex);
    return static_cast<int>(skel.boneOffsets.size()) - 1;
}

// [12.19 추가 ]재질 하나가 가리키는 베이스 컬러 파일 이름. 없으면 빈 문자열.
// [12.25] 배경 텍스쳐 사용을 위해 ModelLoader.cpp로 옮김
//static std::string MaterialTextureName(const aiScene* scene, unsigned int materialIndex)
//{
//    if (materialIndex >= scene->mNumMaterials) return {};
//    const aiMaterial* mat = scene->mMaterials[materialIndex];
//    aiString tex;
//    if (mat->GetTexture(aiTextureType_DIFFUSE, 0, &tex) != AI_SUCCESS &&
//        mat->GetTexture(aiTextureType_BASE_COLOR, 0, &tex) != AI_SUCCESS)
//        return {};
//
//    const std::string full = tex.C_Str();
//    if (full.empty() || full[0] == '*') return {};      // FBX 안에 묻힌 텍스처는 미지원
//    const size_t slash = full.find_last_of("/\\");
//    return (slash == std::string::npos) ? full : full.substr(slash + 1);
//}

SkinnedMeshData LoadSkinnedModel(const std::string& path, bool normalize,
    const std::string& textureFolder, const std::string& textureOverride)
{
    Assimp::Importer importer;

    // 정적 모델(LoadModel)과 다른 점: PreTransformVertices를 쓰지 않는다.
    // 그 옵션은 노드 변환을 정점에 구워 넣고 뼈 정보를 없애 버린다.
    const unsigned int flags =
        aiProcess_Triangulate |
        aiProcess_JoinIdenticalVertices |
        aiProcess_GenSmoothNormals |
        aiProcess_LimitBoneWeights |   // 정점 하나에 뼈 최대 4개
        aiProcess_ConvertToLeftHanded;      // 노드, 뼈 오프셋, 애니메이션까지 같이 바뀐다

    const aiScene* scene = importer.ReadFile(path, flags);
    if (!scene || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) || !scene->mRootNode || scene->mNumMeshes == 0)
        throw std::runtime_error(std::string("Assimp: ") + importer.GetErrorString());

    PrintMaterials(scene, path);    // 12.25 추가: 캐릭터 재질과 텍스처 이름 확인용 출력

    SkinnedMeshData data;
    Skeleton& skel = data.skeleton;

    // --- 1) 노드 계층 ---
    std::unordered_map<std::string, int> nameToNode;
    std::vector<int> meshToNode(scene->mNumMeshes, 0);
    CollectNodes(scene->mRootNode, -1, skel, nameToNode, meshToNode);

    // 같은 이름의 뼈가 여러 메시에 나오면 같은 팔레트 번호를 쓴다.
    std::unordered_map<std::string, int> boneByName;

    data.diffuseTexture = FindDiffuseTextureName(scene);   // 12.25 다시 살림 (첫 재질의 텍스처 이름, 참고용)
    // hasTexture는 아래 반복문에서 파츠마다 따로 정한다. (예전의 전체 공통 hasTexture는 쓰지 않음)

    // --- 2) 메시: 정점 + 뼈 가중치 ---
    // 12. 19 반목문 시작 부분 변경 hasTexutre가 메시다가 따로 정해 지도록
    for (unsigned int m = 0; m < scene->mNumMeshes; ++m)
    {
        const aiMesh* mesh = scene->mMeshes[m];
        const uint32_t baseVertex = static_cast<uint32_t>(data.vertices.size());

        // --- 이 파츠의 텍스처 정하기 ---
        //   1) override  2) Assets/<파츠이름>_basecolor.png  3) FBX 재질이 가리키는 파일
        const std::string partName = skel.nodes[meshToNode[m]].name;
        std::string texName = textureOverride;

        // 12.25 수정: 주석 처리되어 있던 블록을 다시 살림.
        //   이 블록이 꺼져 있으면 texName이 항상 빈 문자열이라 모든 파츠가 "텍스처 없음"이 된다.
        if (texName.empty())
        {
            const std::string partFile = partName + "_basecolor.png";      // 12.25 예) "Belt_basecolor.png"
            if (std::filesystem::exists(textureFolder + partFile))
            {
                texName = partFile;
            }
            else
            {
                // 12.25 추가: 못 찾았을 때 어떤 경로를 확인했는지 출력
                OutputDebugStringA(("[Skeleton]   no file: " + textureFolder + partFile + "\n").c_str());
                texName = MaterialTextureName(scene, mesh->mMaterialIndex); // 파츠 파일이 없으면 FBX 재질이 가리키는 파일
            }
        }

        if (!texName.empty() && !std::filesystem::exists(textureFolder + texName))
            texName.clear();
        const bool hasTexture = !texName.empty();   // 없으면 정점 색을 법선 색으로 (어느 파츠가 빠졌는지 보이게)

        for (unsigned int i = 0; i < mesh->mNumVertices; ++i)
        {
            const aiVector3D& p = mesh->mVertices[i];
            SkinnedVertex v{};
            v.position = XMFLOAT3(p.x, p.y, p.z);

            if (mesh->HasTextureCoords(0))
                v.uv = XMFLOAT2(mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y);

            if (hasTexture || !mesh->HasNormals())
            {
                v.color = XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f);
            }
            else
            {
                const aiVector3D& n = mesh->mNormals[i];
                v.color = XMFLOAT4(n.x * 0.5f + 0.5f, n.y * 0.5f + 0.5f, n.z * 0.5f + 0.5f, 1.0f);
            }
            data.vertices.push_back(v);
        }

        // 뼈 가중치
        for (unsigned int b = 0; b < mesh->mNumBones; ++b)
        {
            const aiBone* bone = mesh->mBones[b];
            const std::string name = bone->mName.C_Str();

            auto nodeIt = nameToNode.find(name);
            if (nodeIt == nameToNode.end())
            {
                OutputDebugStringA(("[Skeleton] bone without node, skipped: " + name + "\n").c_str());
                continue;
            }

            int boneIndex;
            auto found = boneByName.find(name);
            if (found != boneByName.end())
            {
                boneIndex = found->second;
            }
            else
            {
                boneIndex = static_cast<int>(skel.boneOffsets.size());
                skel.boneOffsets.push_back(ToXM(bone->mOffsetMatrix));
                skel.boneNodes.push_back(nodeIt->second);
                skel.nodes[nodeIt->second].isBone = true;
                boneByName[name] = boneIndex;
            }

            for (unsigned int w = 0; w < bone->mNumWeights; ++w)
            {
                const aiVertexWeight& vw = bone->mWeights[w];
                AddBoneInfluence(data.vertices[baseVertex + vw.mVertexId], boneIndex, vw.mWeight);
            }
        }

        // 가중치가 없는 정점(또는 뼈 없는 메시 전체)은 메시의 노드에 통째로 붙인다.
        int rigidBone = -1;
        for (unsigned int i = 0; i < mesh->mNumVertices; ++i)
        {
            SkinnedVertex& v = data.vertices[baseVertex + i];
            const float sum = v.boneWeights[0] + v.boneWeights[1] + v.boneWeights[2] + v.boneWeights[3];
            if (sum <= 0.0f)
            {
                if (rigidBone < 0) rigidBone = AddRigidBone(skel, meshToNode[m]);
                v.boneIndices[0] = static_cast<uint8_t>(rigidBone);
                v.boneWeights[0] = 1.0f;
            }
            else
            {
                for (float& w : v.boneWeights) w /= sum;    // 합이 정확히 1이 되게
            }
        }

        // 12,19 추가. 
        SubMesh sub;
        sub.name = partName;
        sub.texture = texName;
        sub.indexStart = static_cast<uint32_t>(data.indices.size());

        for (unsigned int f = 0; f < mesh->mNumFaces; ++f)
        {
            const aiFace& face = mesh->mFaces[f];
            if (face.mNumIndices != 3) continue;
            for (unsigned int k = 0; k < 3; ++k)
                data.indices.push_back(baseVertex + face.mIndices[k]);
        }

        sub.indexCount = static_cast<uint32_t>(data.indices.size()) - sub.indexStart;
        if (sub.indexCount > 0)
        {
            data.subMeshes.push_back(sub);
            OutputDebugStringA(("[Skeleton] part '" + partName + "' -> " +
                (hasTexture ? "'" + texName + "'" : std::string("(no texture, normal colors)")) +
                "\n").c_str());
        }
    }

    if (data.indices.empty())
        throw std::runtime_error("Assimp: no triangles in " + path);
    if (skel.BoneCount() > Skeleton::kMaxBones)
        throw std::runtime_error("Too many bones in " + path + " (raise Skeleton::kMaxBones and gBones)");

    // --- 3) 루트 보정: 루트 노드 변환의 역행렬 ---
    const XMMATRIX rootBind = XMLoadFloat4x4(&skel.nodes[0].bindLocal);
    XMVECTOR det;
    const XMMATRIX globalInverse = XMMatrixInverse(&det, rootBind);
    XMStoreFloat4x4(&skel.rootFix, globalInverse);

    std::vector<XMFLOAT4X4> bindLocals;
    skel.GetBindLocals(bindLocals);
    skel.ComputePalette(bindLocals, skel.bindPalette);

    // --- 4) 크기 맞추기: 기본 자세로 정점을 옮겨 본 뒤 그 크기로 정규화 값을 정한다 ---
    //     정점 자체는 건드리지 않는다. (정점만 바꾸면 뼈와 크기가 어긋난다) 루트 보정에 곱해 넣는다.
    XMFLOAT3 minP(FLT_MAX, FLT_MAX, FLT_MAX), maxP(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (const SkinnedVertex& v : data.vertices)
    {
        XMVECTOR pos = XMVectorZero();
        const XMVECTOR local = XMVectorSet(v.position.x, v.position.y, v.position.z, 1.0f);
        for (int k = 0; k < 4; ++k)
        {
            if (v.boneWeights[k] <= 0.0f) continue;
            pos += v.boneWeights[k] * XMVector3Transform(local, XMLoadFloat4x4(&skel.bindPalette[v.boneIndices[k]]));
        }
        XMFLOAT3 p;
        XMStoreFloat3(&p, pos);
        minP.x = (std::min)(minP.x, p.x); maxP.x = (std::max)(maxP.x, p.x);
        minP.y = (std::min)(minP.y, p.y); maxP.y = (std::max)(maxP.y, p.y);
        minP.z = (std::min)(minP.z, p.z); maxP.z = (std::max)(maxP.z, p.z);
    }

    const float longest = (std::max)({ maxP.x - minP.x, maxP.y - minP.y, maxP.z - minP.z });
    if (normalize && longest > 0.0f)
    {
        const float scale = 2.0f / longest;
        const XMMATRIX fit = XMMatrixTranslation(-(minP.x + maxP.x) * 0.5f, -(minP.y + maxP.y) * 0.5f, -(minP.z + maxP.z) * 0.5f)
            * XMMatrixScaling(scale, scale, scale);
        XMStoreFloat4x4(&skel.rootFix, globalInverse * fit);
        skel.ComputePalette(bindLocals, skel.bindPalette);
    }

    // --- 5) 확인용 출력 ---
    char msg[256];
    sprintf_s(msg, "[Skeleton] %s  nodes %zu, bones %u, vertices %zu, bind size %.2f x %.2f x %.2f\n",
        path.c_str(), skel.nodes.size(), skel.BoneCount(), data.vertices.size(),
        maxP.x - minP.x, maxP.y - minP.y, maxP.z - minP.z);
    OutputDebugStringA(msg);
    skel.PrintHierarchy();

    return data;
}