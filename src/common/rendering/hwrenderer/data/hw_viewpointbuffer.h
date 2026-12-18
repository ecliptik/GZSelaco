#pragma once
#include "tarray.h"
#include "hwrenderer/data/buffers.h"

struct HWViewpointUniforms;
class FRenderState;

class HWViewpointBuffer
{
	IDataBuffer *mBuffer;
	IDataBuffer* mBufferPipeline[HW_MAX_PIPELINE_BUFFERS];
	int mPipelineNbr;
	int mPipelinePos = 0;
	bool mExplicitSelect;

	unsigned int mBufferSize;
	unsigned int mBlockAlign;
	unsigned int mUploadIndex;
	unsigned int mLastMappedIndex;
	unsigned int mByteSize;
	TArray<bool> mClipPlaneInfo;

	unsigned int mBlockSize;

	void CheckSize();

public:

	// With explicitSelect, Clear() does not move to the next pipeline buffer: the backend
	// picks it once per frame with SelectPipelineBuffer() (Vulkan, by frame slot).
	HWViewpointBuffer(int pipelineNbr = 1, bool explicitSelect = false);
	~HWViewpointBuffer();
	void Clear();
	void SelectPipelineBuffer(int pos);
	IDataBuffer* GetBuffer() const { return mBuffer; }
	int Bind(FRenderState &di, unsigned int index);
	void Set2D(FRenderState &di, int width, int height, int pll = 0);
	int SetViewpoint(FRenderState &di, HWViewpointUniforms *vp);
	unsigned int GetBlockSize() const { return mBlockSize; }
};

