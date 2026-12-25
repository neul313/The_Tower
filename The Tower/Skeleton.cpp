#include "Skeleton.h"
#include "ModelLoader.h"    // FindDiffuseTextureName

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <assimp/config.h> 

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

// 12.26 이름에 part가 들어간 첫 애니메이션 번호
int Skeleton::FindAnimation(const std::string& part) const
{
    for (size_t i = 0; i < animations.size(); ++i)
        if (animations[i].name.find(part) != std::string::npos)
            return static_cast<int>(i);
    return -1;
}

// --------------------------------------------------------------------------
// 12.26 애니메이션 보간
// --------------------------------------------------------------------------

// time을 사이에 둔 두 키 번호(i0, i1)와 그 사이 비율(t, 0~1)을 찾는다.
// 범위 밖이면 처음이나 마지막 키에 고정한다.
template <class Key>
static void FindKeys(const std::vector<Key>& keys, float time, size_t& i0, size_t& i1, float& t)
{
    if (keys.size() == 1 || time <= keys.front().time) { i0 = i1 = 0; t = 0.0f; return; }
    if (time >= keys.back().time) { i0 = i1 = keys.size() - 1; t = 0.0f; return; }

    // time보다 뒤에 있는 첫 키 (키는 시간순이라 이분 탐색)
    auto it = std::upper_bound(keys.begin(), keys.end(), time,
        [](float v, const Key& k) { return v < k.time; });
    i1 = static_cast<size_t>(it - keys.begin());
    i0 = i1 - 1;

    const float span = keys[i1].time - keys[i0].time;
    t = (span > 0.0f) ? (time - keys[i0].time) / span : 0.0f;
}

void AnimationClip::Sample(float time, std::vector<XMFLOAT4X4>& locals) const
{
    for (const NodeTrack& track : tracks)
    {
        // 기본 자세를 크기/회전/위치로 분해해 둔다. 키가 없는 성분은 이 값을 그대로 쓴다.
        XMVECTOR S, R, T;
        XMMatrixDecompose(&S, &R, &T, XMLoadFloat4x4(&locals[track.node]));

        size_t i0, i1;
        float  t;
        if (!track.positions.empty())
        {
            FindKeys(track.positions, time, i0, i1, t);
            T = XMVectorLerp(XMLoadFloat3(&track.positions[i0].value),
                XMLoadFloat3(&track.positions[i1].value), t);
        }
        if (!track.rotations.empty())
        {
            // 회전을 선형 보간하면 길이가 줄어 찌그러진다. 구면 선형 보간(Slerp)을 쓴다.
            FindKeys(track.rotations, time, i0, i1, t);
            R = XMQuaternionSlerp(XMLoadFloat4(&track.rotations[i0].value),
                XMLoadFloat4(&track.rotations[i1].value), t);
        }

        // 행 벡터: 크기 -> 회전 -> 위치 순서로 곱한다 (Transform::GetWorld와 같은 순서)
        const XMMATRIX local = XMMatrixScalingFromVector(S) * XMMatrixRotationQuaternion(R) * XMMatrixTranslationFromVector(T);
        XMStoreFloat4x4(&locals[track.node], local);
    }
}
// ---------------------------------------------------------------------------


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


// 12.26 ---------------------------------------------------------------------------
// 12.26 루트 뼈(Hips)의 위치 키를 쓸지. 캐릭터가 날아가거나 땅에 박히면 false로 바꿔 본다.
static constexpr bool kUseRootTranslation = true;

// 12.26 aiScene의 애니메이션을 읽어 skeleton의 뼈 번호에 연결한다. 시간은 틱 -> 초로 바꿔 둔다.
//   - 뼈가 아닌 노드(Armature 등)의 트랙은 버린다. (파일마다 단위가 달라 캐릭터 크기가 바뀌는 것 방지)
//   - 위치 키는 루트 뼈만 쓴다. 나머지 뼈는 기본 자세 위치 -> 다른 체형으로 만든 애니메이션도 팔다리 길이 유지
static std::vector<AnimationClip> ReadAnimations(const aiScene* scene, const Skeleton& skel)
{
    std::unordered_map<std::string, int> nodeByName;
    for (size_t i = 0; i < skel.nodes.size(); ++i)
        nodeByName[skel.nodes[i].name] = static_cast<int>(i);

    std::vector<AnimationClip> clips;
    for (unsigned int a = 0; a < scene->mNumAnimations; ++a)
    {
        const aiAnimation* anim = scene->mAnimations[a];
        const double tps = (anim->mTicksPerSecond > 0.0) ? anim->mTicksPerSecond : 25.0;   // 0이면 Assimp 기본값

        AnimationClip clip;
        clip.name = anim->mName.C_Str();
        clip.duration = static_cast<float>(anim->mDuration / tps);

        int skipped = 0;
        std::string skippedNames;
        for (unsigned int c = 0; c < anim->mNumChannels; ++c)
        {
            const aiNodeAnim* ch = anim->mChannels[c];
            auto it = nodeByName.find(ch->mNodeName.C_Str());
            if (it == nodeByName.end() || !skel.nodes[it->second].isBone)
            {
                if (skipped < 3) skippedNames += std::string(" ") + ch->mNodeName.C_Str();
                ++skipped;
                continue;
            }

            const int  node = it->second;
            const int  parent = skel.nodes[node].parent;
            const bool isRoot = (parent < 0) || !skel.nodes[parent].isBone;    // 부모가 뼈가 아니면 루트 뼈 (= Hips)

            NodeTrack track;
            track.node = node;

            if (isRoot && kUseRootTranslation)
            {
                for (unsigned int k = 0; k < ch->mNumPositionKeys; ++k)
                {
                    const aiVectorKey& key = ch->mPositionKeys[k];
                    track.positions.push_back({ static_cast<float>(key.mTime / tps),
                                                XMFLOAT3(key.mValue.x, key.mValue.y, key.mValue.z) });
                }
            }
            for (unsigned int k = 0; k < ch->mNumRotationKeys; ++k)
            {
                const aiQuatKey& key = ch->mRotationKeys[k];
                // Assimp 쿼터니언은 (w, x, y, z), DirectXMath는 (x, y, z, w) 순서
                track.rotations.push_back({ static_cast<float>(key.mTime / tps),
                                            XMFLOAT4(key.mValue.x, key.mValue.y, key.mValue.z, key.mValue.w) });
            }
            clip.tracks.push_back(std::move(track));
        }

        char msg[256];
        sprintf_s(msg, "[Anim] '%s'  %.2f s  tracks %zu  skipped %d", clip.name.c_str(), clip.duration, clip.tracks.size(), skipped);
        OutputDebugStringA((std::string(msg) + (skipped ? "  (e.g." + skippedNames + ")" : "") + "\n").c_str());
        clips.push_back(std::move(clip));
    }
    return clips;
}
// ---------------------------------------------------------------------------12.26

SkinnedMeshData LoadSkinnedModel(const std::string& path, bool normalize,
    const std::string& textureFolder, const std::string& textureOverride)
{
    Assimp::Importer importer;

    // 12.26 피벗을 노드 변환에 합쳐서 $AssimpFbx$ 보조 노드를 만들지 않는다.
    // 애니메이션(LoadAnimations)과 같은 설정이어야 뼈 회전값의 기준이 맞는다.
    // 다르면 PreRotation이 두 번 적용돼서 팔다리가 꺾인다.
    // 제발제발제발 정상적으로 나와주라
    importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);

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
        unsigned int unweighted = 0;        // 12.26 확인용: 가중치 없는 정점 수. 캐릭터가 이상하게 되서 확인용. 


        for (unsigned int i = 0; i < mesh->mNumVertices; ++i)
        {
            SkinnedVertex& v = data.vertices[baseVertex + i];
            const float sum = v.boneWeights[0] + v.boneWeights[1] + v.boneWeights[2] + v.boneWeights[3];
            if (sum <= 0.0f)
            {
                if (rigidBone < 0) rigidBone = AddRigidBone(skel, meshToNode[m]);
                v.boneIndices[0] = static_cast<uint8_t>(rigidBone);
                v.boneWeights[0] = 1.0f;
                ++unweighted;               // 12.26
            }
            else
            {
                for (float& w : v.boneWeights) w /= sum;    // 합이 정확히 1이 되게
            }
        }

        // 12.26 확인용 출력: 0이 아니면 그 정점들은 애니메이션을 따라가지 않는다
        if (unweighted > 0)
        {
            char msg[160];
            sprintf_s(msg, "[Skeleton]   part '%s': %u of %u vertices have no bone weights\n",
                partName.c_str(), unweighted, mesh->mNumVertices);
            OutputDebugStringA(msg);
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


// 12.26 애니메이션 전용 FBX 읽기
std::vector<AnimationClip> LoadAnimations(const std::string& path, const Skeleton& skeleton)
{
    Assimp::Importer importer;
    // FBX의 피벗 정보 때문에 "mixamorig:Hips_$AssimpFbx$_Rotation" 같은 보조 노드가 생기면
    // 트랙 이름이 뼈 이름과 안 맞는다. 피벗을 노드 변환에 합쳐서 보조 노드를 만들지 않게 한다.
    importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);

    // 캐릭터와 같은 좌표계 변환을 해야 키 값이 맞는다.
    const aiScene* scene = importer.ReadFile(path, aiProcess_ConvertToLeftHanded);
    if (!scene || !scene->mRootNode)
        throw std::runtime_error(std::string("Assimp: ") + importer.GetErrorString());

    std::vector<AnimationClip> clips = ReadAnimations(scene, skeleton);
    if (clips.empty())
        OutputDebugStringA(("[Anim] no animations in " + path + "\n").c_str());
    return clips;
}